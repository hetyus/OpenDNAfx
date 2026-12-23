import tempfile
import unittest
from pathlib import Path
from check_core_stack import audit, parse

class StackTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.report = self.directory / "fixture.su"

    def test_static_and_bounded(self):
        self.report.write_text("a.c:1:2:f\t64\tstatic\na.c:2:1:g\t128\tdynamic,bounded\n")
        result = audit(self.directory, ("fixture",), frozenset(("fixture",)))
        self.assertEqual(result["audio_frame_sum"], 192)
        self.assertEqual(result["top_frames"][0][0], 128)

    def test_unbounded(self):
        self.report.write_text("a.c:1:2:f\t32\tdynamic\n")
        with self.assertRaisesRegex(ValueError, "unbounded"):
            parse(self.report)

    def test_huge_frame(self):
        self.report.write_text("a.c:1:2:f\t2049\tstatic\n")
        with self.assertRaisesRegex(ValueError, "limit"):
            parse(self.report)

    def test_aggregate(self):
        self.report.write_text("".join(f"a.c:1:1:f{i}\t2048\tstatic\n" for i in range(5)))
        with self.assertRaisesRegex(ValueError, "frame sum"):
            audit(self.directory, ("fixture",), frozenset(("fixture",)))

    def test_missing_empty_malformed(self):
        with self.assertRaises(OSError):
            parse(self.report)
        self.report.write_text("")
        with self.assertRaisesRegex(ValueError, "empty"):
            parse(self.report)
        self.report.write_text("a malformed row\n")
        with self.assertRaisesRegex(ValueError, "malformed"):
            parse(self.report)

if __name__ == "__main__":
    unittest.main()
