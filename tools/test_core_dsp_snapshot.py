import contextlib
import io
from pathlib import Path
import shutil
import subprocess
import unittest

from check_core_dsp_snapshot import assess, bank_geometry, parse_snapshot, report

VALUES = {
    "CPUID": 0x411FC271, "VTOR": 0, "CCR": 0x30000,
    "CPACR": 0xF00000, "MPU_CTRL": 1, "ITCMCR": 0x39,
    "DTCMCR": 0x49, "GPR14": 0xAA0000,
    "GPR16": 0x200007, "GPR17": 0x5FFAAAAA,
}


def frame(values=VALUES):
    return "\n".join(("Info : SWD DPIDR 0x0bd11477",
        "CORE_SNAPSHOT_V1_BEGIN",
        *(f"CORE_SNAPSHOT_V1 {k}=0x{v:08x}" for k, v in values.items()),
        "CORE_SNAPSHOT_V1_END", "shutdown command invoked"))


class SnapshotTest(unittest.TestCase):
    def test_roundtrip(self):
        self.assertEqual(parse_snapshot(frame()), VALUES)
        self.assertFalse(assess(VALUES))
        self.assertEqual(bank_geometry(VALUES["GPR17"]),
                         {"DTCM": 10, "ITCM": 4, "OCRAM": 2})

    def test_missing_and_invalid(self):
        good = frame()
        for bad in (
            good.replace("CORE_SNAPSHOT_V1_END", ""),
            good.replace("CORE_SNAPSHOT_V1 VTOR=0x00000000\n", ""),
            good.replace("0x411fc271", "0x411fc27"),
            good.replace("VTOR=", "UNKNOWN="),
            good.replace("CORE_SNAPSHOT_V1_BEGIN", "CORE_SNAPSHOT_V1_BEGIN\nCORE_SNAPSHOT_V1_BEGIN"),
            good.replace("CORE_SNAPSHOT_V1_END", "CORE_SNAPSHOT_V1 CPUID=0x411fc271\nCORE_SNAPSHOT_V1_END"),
            good.replace("CORE_SNAPSHOT_V1_END", "Error: Failed to read memory\nCORE_SNAPSHOT_V1_END"),
            good + "\nError: Failed to read memory",
            good + "\nCORE_SNAPSHOT_V1_END",
            good.replace("CORE_SNAPSHOT_V1_END", "unexpected output\nCORE_SNAPSHOT_V1_END"),
        ):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    parse_snapshot(bad)

    def test_gate_conditions(self):
        for key, value in (("CPUID", 0x410FC241), ("VTOR", 0x60002000),
                           ("GPR17", 0), ("GPR14", 0), ("GPR16", 0),
                           ("ITCMCR", 0), ("DTCMCR", 0)):
            with self.subTest(key=key):
                self.assertTrue(assess({**VALUES, key: value}))

    def test_report_does_not_authorize_execution(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(report(VALUES), 0)
        self.assertIn("D-cache=True", out.getvalue())
        self.assertIn("NO_EXECUTION_OR_FLASH_AUTHORIZATION", out.getvalue())
        self.assertIn("CONSISTENT_READ_ONLY_SNAPSHOT", out.getvalue())

    @unittest.skipUnless(shutil.which("tclsh"), "Tcl interpreter unavailable")
    def test_script_read_whitelist_and_failure_stop(self):
        # Mock only the allowed OpenOCD commands. No adapter or target exists.
        cfg = Path(__file__).with_name("core_dsp_snapshot.cfg")
        pairs = zip(("0xE000ED00", "0xE000ED08", "0xE000ED14",
                     "0xE000ED88", "0xE000ED94", "0xE000EF90",
                     "0xE000EF94", "0x400AC038", "0x400AC040",
                     "0x400AC044"), VALUES.values())
        mapping = " ".join(f"{a} {v}" for a, v in pairs)
        mock = """
rename source real_source
proc find {name} {return $name}
proc source {name} {
    if {$name ne "interface/raspberrypi-native.cfg"} {error "unexpected config"}
}
foreach name {transport adapter reset_config swd dap target gdb telnet tcl init shutdown} {
    proc $name args {}
}
proc echo {msg} {puts $msg}
proc read_memory {addr width count} {
    global registers fail reads
    if {$width != 32 || $count != 1 || ![dict exists $registers $addr]} {
        error "unexpected read"
    }
    lappend reads $addr
    if {$fail && [llength $reads] == 3} {error "synthetic read failure"}
    return [dict get $registers $addr]
}
"""
        for fail in (0, 1):
            script = (mock + f'\nset registers {{{mapping}}}\nset fail {fail}\n'
                      + 'set reads {}\n'
                      + f'if {{[catch {{real_source {{{cfg}}}}} msg]}} {{puts stderr $msg; exit 1}}\n'
                      + 'if {[llength $reads] != 10 || [llength [lsort -unique $reads]] != 10} {exit 2}\n')
            run = subprocess.run(["tclsh"], input=script, text=True,
                                 capture_output=True)
            if fail:
                self.assertNotEqual(run.returncode, 0)
                self.assertNotIn("CORE_SNAPSHOT_V1_END", run.stdout)
            else:
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertEqual(parse_snapshot(run.stdout), VALUES)


if __name__ == "__main__":
    unittest.main()
