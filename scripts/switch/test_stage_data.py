"""Exercise retail data staging without the game assets or SDK."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).with_name("stage-data.py")


class StagingTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.d1 = self.root / "Descent Retail"
        self.sd = self.root / "test SD"
        self.d1.mkdir()
        for name in ("DESCENT.HOG", "Descent.PIG", "EXISTING.PLR", "SETUP.EXE"):
            (self.d1 / name).write_text(name)

    def stage(self, *extra):
        return subprocess.run([sys.executable, SCRIPT, self.sd, "--d1", self.d1, *extra],
                              capture_output=True, text=True)

    def test_case_normalization_and_repeat_install(self):
        self.assertEqual(self.stage().returncode, 0)
        installed = self.sd / "switch/dxx-rebirth-data/d1"
        self.assertEqual({p.name for p in installed.iterdir()}, {"descent.hog", "descent.pig"})
        (installed / "saves").mkdir()
        pilot = installed / "saves/test.plr"
        pilot.write_text("pilot")
        self.assertEqual(self.stage().returncode, 0)
        self.assertEqual(pilot.read_text(), "pilot")
        self.assertEqual((installed / "descent.pig").read_text(), "Descent.PIG")

    def test_demos_from_any_subdirectory(self):
        (self.d1 / "DESCENT.DEM").write_text("top")
        (self.d1 / "DEMOS").mkdir()
        (self.d1 / "DEMOS/Level18.Dem").write_text("nested")
        self.assertEqual(self.stage().returncode, 0)
        demos = self.sd / "switch/dxx-rebirth-data/d1/saves/demos"
        self.assertEqual({p.name: p.read_text() for p in demos.iterdir()},
                         {"descent.dem": "top", "level18.dem": "nested"})

    def test_incomplete_second_game(self):
        result = self.stage("--d2", self.d1)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("descent2.hog", result.stderr)
        self.assertFalse(self.sd.exists())


if __name__ == "__main__":
    unittest.main()
