#!/usr/bin/env python3
"""Unit tests for tools/screenshots/screenshot_archive.py (asset-free, temporary root)."""
import csv
import os
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "screenshots"))
import screenshot_archive as sa  # noqa: E402

PNG = b"\x89PNG\r\n\x1a\n" + b"\0" * 32


class ArchiveTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name) / "screenshots"
        os.environ["COPLAND_SCREENSHOT_ROOT"] = str(self.root)
        os.environ.pop("COPLAND_NO_SCREENSHOT_ARCHIVE", None)
        self.run = Path(self.tmp.name) / "runs" / "20261130_171500_STRESS_07_display_depth_torture"
        (self.run / "screenshots").mkdir(parents=True)

    def tearDown(self):
        os.environ.pop("COPLAND_SCREENSHOT_ROOT", None)
        self.tmp.cleanup()

    def shot(self, name, data=PNG):
        p = self.run / "screenshots" / name
        p.write_bytes(data)
        return p

    def rows(self):
        with open(self.root / "index.csv") as f:
            return list(csv.DictReader(f))

    def test_layout_and_index(self):
        dest = sa.archive_screenshot(self.shot("00_desktop.png"), machine="pm7500", meta={"cpu": "601", "ram_mb": 128})
        self.assertEqual(dest, self.root / "2026-11-30" / "20261130_171500_STRESS_07_display_depth_torture_pm7500" / "00_desktop.png")
        r = self.rows()
        self.assertEqual(len(r), 1)
        self.assertEqual((r[0]["machine"], r[0]["cpu"], r[0]["ram_mb"]), ("pm7500", "601", "128"))

    def test_identical_copy_not_duplicated(self):
        p = self.shot("01.png")
        sa.archive_screenshot(p, machine="pmg3dt")
        sa.archive_screenshot(p, machine="pmg3dt")
        self.assertEqual(len(self.rows()), 1)

    def test_changed_content_gets_new_name(self):
        p = self.shot("_seek_grab.png")
        sa.archive_screenshot(p, machine="pm7500")
        p.write_bytes(PNG + b"x")
        dest = sa.archive_screenshot(p, machine="pm7500")
        self.assertEqual(dest.name, "_seek_grab_2.png")
        self.assertEqual(len(self.rows()), 2)

    def test_machine_from_run_id_and_untimestamped_run(self):
        d = Path(self.tmp.name) / "out_pmg3dt_probe"
        d.mkdir()
        (d / "a.png").write_bytes(PNG)
        dest = sa.archive_screenshot(d / "a.png")
        self.assertIn("pmg3dt", dest.parent.name)
        self.assertRegex(dest.parent.name, r"^\d{8}_\d{6}_out_pmg3dt_probe$")

    def test_disabled_and_missing_file(self):
        os.environ["COPLAND_NO_SCREENSHOT_ARCHIVE"] = "1"
        self.assertIsNone(sa.archive_screenshot(self.shot("x.png")))
        os.environ.pop("COPLAND_NO_SCREENSHOT_ARCHIVE")
        self.assertIsNone(sa.archive_screenshot(self.run / "nope.png"))
        self.assertFalse((self.root / "index.csv").exists())

    def test_concurrent_writers_one_header_every_row(self):
        """Eight processes archive different shots at once: one header, eight whole rows, eight files."""
        import subprocess
        files = [self.shot(f"p{i}.png", PNG + bytes([i])) for i in range(8)]
        code = ("import sys; sys.path.insert(0, %r); import screenshot_archive as sa; "
                "sa.archive_screenshot(sys.argv[1], machine=sys.argv[2])" % str(REPO / "tools" / "screenshots"))
        procs = [subprocess.Popen([sys.executable, "-c", code, str(f), ("pm7500", "pmg3dt", "pm7100")[i % 3]],
                                  env=dict(os.environ)) for i, f in enumerate(files)]
        for p in procs:
            self.assertEqual(p.wait(), 0)
        text = (self.root / "index.csv").read_text().splitlines()
        self.assertEqual(text.count(",".join(sa.FIELDS)), 1)
        self.assertEqual(len(self.rows()), 8)
        self.assertEqual(len({r["sha256"] for r in self.rows()}), 8)


if __name__ == "__main__":
    unittest.main(verbosity=2)
