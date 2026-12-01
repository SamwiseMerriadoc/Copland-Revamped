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


if __name__ == "__main__":
    unittest.main(verbosity=1)
