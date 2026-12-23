"""Link real synthetic host objects; never use any stock firmware."""
import subprocess
import tempfile
import unittest
from pathlib import Path
from check_core_layout import audit

SCRIPT = Path(__file__).resolve().parents[1] / "firmware/src/core_m1_layout.ld"


class TestLayout(unittest.TestCase):
    def link(self, source, *, fail=False):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)
            (p/"in.c").write_text(source)
            # Ubuntu x86 GCC defaults may emit an allocated CET property note.
            # Synthetic firmware sections must not inherit host security metadata.
            subprocess.run(["cc", "-c", "-fcf-protection=none", "-fno-pie",
                            "-fno-stack-protector", "-fno-asynchronous-unwind-tables",
                            "-fno-unwind-tables", "-ffunction-sections",
                            "-fdata-sections", str(p/"in.c"), "-o", str(p/"in.o")],
                           check=True)
            r = subprocess.run(["ld", "-r", "-T", str(SCRIPT), "-o",
                                str(p/"out.o"), str(p/"in.o")], capture_output=True)
            if fail:
                self.assertNotEqual(r.returncode, 0, r.stderr.decode())
                self.assertIn(fail, r.stderr.decode())
                return
            self.assertEqual(r.returncode, 0, r.stderr.decode())
            return (p/"out.o").read_bytes()

    def test_normal(self):
        data = self.link('int a=1; int b[1024]; int f(void){return a+b[0];}'
                         '__attribute__((section(".ramfunc"))) int g(void){return 1;}')
        result = audit(data, require_arm=False)
        self.assertGreater(result["sections"][".ramfunc"], 0)
        self.assertGreaterEqual(result["sections"][".bss"], 4096)
        self.assertEqual(result["xip_provisional_extra_reserve_bytes"], 1344)
        with self.assertRaises(ValueError):
            audit(data)  # host ELF is rejected in ARM mode

    def test_forbidden(self):
        for name in (".boot_hdr", ".vectors", ".sdram", ".ocram"):
            with self.subTest(name=name):
                self.link(f'__attribute__((section("{name}"))) int a=1;', fail="Core audit forbids boot/vectors/external RAM")

    def test_oversized(self):
        self.link("char a[320*1024];", fail="Core DTCM/stack budget exceeded")

    def test_vector_reserve(self):
        # Would fit the previous 256 B margin but not the new 1344 B margin.
        self.link("const char a[0xBCE00-1024]={1};", fail="Core XIP envelope exceeded")

    def test_orphan(self):
        data = self.link("int f(void){return 1;} int a=1;")
        # Inject an unexpected allocated name in the section string table.
        self.assertIn(b".data\0", data)
        data = data.replace(b".data\0", b".junk\0")
        with self.assertRaisesRegex(ValueError, "unexpected/duplicate"):
            audit(data, require_arm=False)

    def test_nonrelocatable(self):
        data = bytearray(self.link("int f(void){return 1;}"))
        data[16:18] = b"\x02\x00"  # ET_EXEC
        with self.assertRaisesRegex(ValueError, "ET_REL"):
            audit(data, require_arm=False)


if __name__ == "__main__":
    unittest.main()
