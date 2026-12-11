#!/usr/bin/env python3
"""
test_cst_host.py — asset-free tests for the B3 CST host driver (tests/b3_stress_suite/run_cst.py):
Rule-14 classification of Low-Level Nub traffic, RESULT-line parsing, and the Forth source
preparation sent to Open Firmware.
"""
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tests/b3_stress_suite"))
import run_cst  # noqa: E402


def ev(t, msg="", **kw):
    return {"type_hex": t, "msg": msg, **kw}


class CstHostTests(unittest.TestCase):
    def test_classify_separates_expected_and_unexpected(self):
        events = [
            ev("0x0451", "[CST] CST-10 BEGIN x"),
            ev("0x044d", declined_to_task_handler=True),
            ev("0x044d", duplicate=True),
            ev("0x0451", "[CST] EXPECT unhandled-task-exception task='CSTs' (stack overflow)"),
            ev("0x0451", "Unhandled task exception at 0x1, task 'CSTs', type kStackOverflowException"),
            ev("0x0451", "[CST] EXPECT-END"),
            ev("0x0451", "Unhandled task exception at 0x2, task 'CSTs', type kAccessException"),
            ev("0x0451", "Unhandled task exception at 0x3, task 'CSTw', type kTrapException", duplicate=True),
            ev("0x0451", "some other nub text"),
        ]
        c = run_cst.classify(events)
        self.assertEqual(c["task_halts_reported"], 1)
        self.assertEqual(c["task_halts_declined"], 1)
        self.assertEqual(len(c["expected_unhandled"]), 1)
        self.assertEqual(c["unexpected"], ["Unhandled task exception at 0x2, task 'CSTs', type kAccessException"])
        self.assertEqual(c["other_nub_messages"], ["some other nub text"])
        self.assertEqual(len(c["telemetry"]), 3)

    def test_result_regex(self):
        m = run_cst.RESULT_RE.match("[CST] CST-07 RESULT PASS faults_recovered=0 ms=812")
        self.assertEqual((m.group(1), m.group(2)), ("CST-07", "PASS"))
        self.assertIsNone(run_cst.RESULT_RE.match("cr .\" [CST] CST-07 RESULT PASS"))

    def test_forth_lines_strip_comments_and_define_ram(self):
        lines = run_cst.forth_lines(128 * 1024 * 1024)
        self.assertEqual(lines[0], "decimal 134217728 value cst-ram")
        self.assertFalse(any(ln.lstrip().startswith("\\") for ln in lines))
        self.assertFalse(any(" \\ " in ln for ln in lines))
        self.assertTrue(any(ln.startswith(": cst01") for ln in lines))
        self.assertTrue(any(ln.startswith(": cst02") for ln in lines))
        self.assertTrue(all(len(ln) < 100 for ln in lines))

    def test_clean_of_text_removes_line_editor_sequences(self):
        raw = b"\x1b[4C\x1b[J\x1b[1@c\x1b[5C\x1b[1@s\x1b[6C\x1b[1@t ok\r\n[CST] CST-01 RESULT PASS ms=1"
        self.assertEqual(run_cst.clean_of_text(raw), "cst ok\n[CST] CST-01 RESULT PASS ms=1")

    def test_continue_bodies_match_host_format(self):
        # op 105 Continue = L{LLD}W (22 B); final W=1 is Power Mac Debugger's "Propagate Exception"
        E = run_cst.E
        self.assertEqual(len(E.LLNUB_CONTINUE_RUN), 22)
        self.assertEqual(len(E.LLNUB_CONTINUE_PROPAGATE), 22)
        self.assertEqual(E.LLNUB_CONTINUE_RUN[-2:], b"\x00\x00")
        self.assertEqual(E.LLNUB_CONTINUE_PROPAGATE[-2:], b"\x00\x01")
        self.assertEqual(E.LLNUB_CONTINUE_PROPAGATE[:-2], E.LLNUB_CONTINUE_RUN[:-2])
        self.assertEqual(E.StressEnvConfig(run_name="t").task_exception_reply, "propagate")


class RunRecordTests(unittest.TestCase):
    """Review 2026-12-10: one verdict per CST run directory, and provenance by content."""

    def test_reconcile_gives_result_json_the_cst_verdict(self):
        import json
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            run_dir = Path(d)
            (run_dir / "result.json").write_text(json.dumps({"verdict": "FATAL_EXCEPTION", "fault_count": 495}))
            self.assertTrue(run_cst.reconcile_session_report(run_dir, "PASS"))
            r = json.loads((run_dir / "result.json").read_text())
            self.assertEqual(r["verdict"], "PASS")
            self.assertEqual(r["verdict_source"], "cst_report.json")
            self.assertEqual(r["session_classifier_verdict"], "FATAL_EXCEPTION")
            self.assertEqual(r["fault_count"], 495)
            # idempotent: a second reconcile keeps the classifier's original verdict
            self.assertTrue(run_cst.reconcile_session_report(run_dir, "FAIL"))
            r = json.loads((run_dir / "result.json").read_text())
            self.assertEqual((r["verdict"], r["session_classifier_verdict"]), ("FAIL", "FATAL_EXCEPTION"))
            self.assertFalse(run_cst.reconcile_session_report(run_dir / "missing", "PASS"))

    def test_copy_and_provenance_hash_by_content(self):
        import hashlib
        import tempfile
        E = run_cst.E
        with tempfile.TemporaryDirectory() as d:
            src, dst, rom, emu = (Path(d) / n for n in ("src.img", "dst.img", "rom", "emu"))
            data = bytes(range(256)) * 40000          # 10.24 MB: more than one 8 MiB copy chunk
            src.write_bytes(data)
            rom.write_bytes(b"rom")
            emu.write_bytes(b"emu")
            want = hashlib.sha256(data).hexdigest()
            self.assertEqual(E.copy_with_sha256(src, dst), want)
            self.assertEqual(dst.read_bytes(), data)
            self.assertEqual(E.sha256_file(dst), want)
            self.assertIsNone(E.sha256_file(Path(d) / "absent"))
            self.assertIsNone(E.sha256_file(None))
            p = E.run_provenance(src, rom, emu, want)
            self.assertEqual(p["image_sha256"], want)
            self.assertEqual(p["rom_sha256"], hashlib.sha256(b"rom").hexdigest())
            self.assertEqual(p["emulator_sha256"], hashlib.sha256(b"emu").hexdigest())
            self.assertEqual(set(p["git"]), {"commit", "branch", "dirty"})
            self.assertIsNone(E.run_provenance(src, Path(d) / "no_rom", emu)["rom_sha256"])


if __name__ == "__main__":
    unittest.main(verbosity=1)
