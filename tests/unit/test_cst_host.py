#!/usr/bin/env python3
"""
test_cst_host.py — asset-free tests for the B3 CST host driver (tests/b3_stress_suite/run_cst.py):
Rule-14 classification of Low-Level Nub traffic, RESULT-line parsing, and the Forth source
preparation sent to Open Firmware; also the comparison harness's automatic verdict
(tests/b3_native_reference/compare/run_compare.py, 2026-12-11), which uses run_cst's template finder.
"""
import sys
import time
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


class CompareVerdictTests(unittest.TestCase):
    """run_compare.program_verdict on synthetic result.json entries (no screenshots, no emulator)."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(REPO / "tests/b3_native_reference/compare"))
        import run_compare
        cls.rc = run_compare
        import tempfile
        cls.tmp = Path(tempfile.mkdtemp())

    def verdict(self, key, steps, completed=True, machine="copland_pm7500"):
        entry = {"completed": completed, "steps": [{"step": "boot", "booted": True}, *steps]}
        if not completed:
            entry["error"] = "RuntimeError: x"
        return self.rc.program_verdict(key, entry, self.tmp, machine)

    def test_clean_program_passes(self):
        self.assertEqual(self.verdict("tt", [{"step": "tt_a01:key:cmd+q", "nub_messages": 2, "task_halts": 0}])["verdict"],
                         "PASS")

    def test_task_halt_fails(self):
        v = self.verdict("tt", [{"step": "tt_a01:key:cmd+q", "task_halts": 1}])
        self.assertEqual(v["verdict"], "FAIL")
        self.assertIn("1 task halts", v["reasons"])

    def test_unhandled_message_fails(self):
        v = self.verdict("cw", [{"step": "cw_a01:open", "notable": [{"msg": "Unhandled task exception at 0x1", "count": 2}]}])
        self.assertEqual(v["verdict"], "FAIL")

    def test_harness_error_is_invalid_not_fail(self):
        self.assertEqual(self.verdict("tt", [], completed=False)["verdict"], "INVALID")

    def test_missing_screenshot_is_invalid(self):
        v = self.verdict("tt", [{"step": "tt_a01:shot:launch"}])
        self.assertEqual(v["verdict"], "INVALID")

    def test_no_boot_is_invalid(self):
        v = self.rc.program_verdict("tt", {"completed": True, "steps": [{"step": "boot", "booted": False}]},
                                    self.tmp, "copland_pm7500")
        self.assertEqual(v["verdict"], "INVALID")

    def test_expected_crash_without_alert_fails_and_halts_allowed(self):
        v = self.verdict("bep_cw", [{"step": "bep_cw:open", "task_halts": 5}])
        self.assertEqual(v["verdict"], "FAIL")
        self.assertEqual(v["reasons"], ["expected crash alert never appeared"])

    def test_run_verdict_is_worst_program(self):
        res = {"machine": "copland_pm7500", "programs": {
            "a": {"completed": True, "steps": [{"step": "boot", "booted": True}]},
            "b": {"completed": False, "error": "x", "steps": [{"step": "boot", "booted": True}]}}}
        self.assertEqual(self.rc.run_verdict(res, self.tmp), "INVALID")
        res["programs"]["c"] = {"completed": True, "steps": [{"step": "boot", "booted": True}, {"step": "c:x", "task_halts": 1}]}
        self.assertEqual(self.rc.run_verdict(res, self.tmp), "FAIL")

    def test_every_copland_machine_has_a_programs_image(self):
        import copland_stress_env as E
        self.assertEqual(sorted(self.rc.M.PROGRAMS_IMAGE_FOR), E.ALL_MACHINES)


class RunRetentionTests(unittest.TestCase):
    """Post-run disk retention (2026-12-11): run_compare.retain_disks and copland_stress_env.retain_disk."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(REPO / "tests/b3_native_reference/compare"))
        import run_compare
        import copland_stress_env
        cls.rc, cls.E = run_compare, copland_stress_env

    def setUp(self):
        import tempfile
        self._td = tempfile.TemporaryDirectory()
        self.tmp = Path(self._td.name)
        self.addCleanup(self._td.cleanup)

    def fake_run(self):
        run_dir = self.tmp / "cmp"
        run_dir.mkdir()
        (run_dir / "copland_source.img").write_bytes(b"S" * 4096)
        result, raw = {"programs": {}}, {}
        for k, v in (("cw", "PASS"), ("hc", "FAIL"), ("tt", "INVALID")):
            sr = self.tmp / f"stress_{k}"
            sr.mkdir()
            raw[k] = bytes(range(256)) * 40 + bytes(100000)
            (sr / "scratch.img").write_bytes(raw[k])
            result["programs"][k] = {"verdict": {"verdict": v}, "steps": [{"step": "boot", "stress_run": str(sr)}]}
        return run_dir, result, raw

    def check_policy(self, policy, kept):
        import hashlib
        import subprocess
        run_dir, result, raw = self.fake_run()
        self.rc.retain_disks(result, run_dir, policy)
        self.assertFalse((run_dir / "copland_source.img").exists())
        self.assertTrue(result["copland_source"]["deleted"])
        for k in ("cw", "hc", "tt"):
            d = result["programs"][k]["disks"][0]
            self.assertFalse((self.tmp / f"stress_{k}" / "scratch.img").exists())
            self.assertEqual(d["sha256"], hashlib.sha256(raw[k]).hexdigest())
            if k in kept:
                back = subprocess.run(["zstd", "-q", "-d", "--long=27", "-c", d["kept"]], capture_output=True).stdout
                self.assertEqual(back, raw[k])
            else:
                self.assertTrue(d.get("deleted"))
                self.assertFalse((self.tmp / f"stress_{k}" / "scratch.img.zst").exists())

    @unittest.skipUnless(__import__("shutil").which("zstd"), "zstd not installed")
    def test_failed_keeps_fail_and_invalid_compressed(self):
        self.check_policy("failed", {"hc", "tt"})

    @unittest.skipUnless(__import__("shutil").which("zstd"), "zstd not installed")
    def test_all_and_none(self):
        self.check_policy("all", {"cw", "hc", "tt"})
        for k in ("cw", "hc", "tt", "cmp"):
            __import__("shutil").rmtree(self.tmp / (f"stress_{k}" if k != "cmp" else k))
        self.check_policy("none", set())

    def test_error_keeps_disk(self):
        import os
        sr = self.tmp / "s"
        sr.mkdir()
        (sr / "scratch.img").write_bytes(b"x" * 1000)
        os.chmod(sr, 0o555)                    # zstd cannot write the .zst next to it
        try:
            rec = self.E.retain_disk(sr / "scratch.img", True)
        finally:
            os.chmod(sr, 0o755)
        if os.geteuid() != 0 and __import__("shutil").which("zstd"):
            self.assertIn("error", rec)
        self.assertTrue((sr / "scratch.img").exists())
        self.assertIsNone(self.E.retain_disk(sr / "missing.img", True))

class HeldButtonTests(unittest.TestCase):
    """machines.Copland.click while the button is held (2026-12-25): a fake session records every call; the fake
    guest cursor sits at the host pointer plus a fixed drift, as under DingusPPC."""

    DRIFT = (15, 23)

    def setUp(self):
        import tempfile
        import types
        sys.path.insert(0, str(REPO / "tests/b3_native_reference/compare"))
        sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
        import copland_stress_env as E
        import machines
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.calls = calls = []
        drift = self.DRIFT

        class Session:
            cfg = types.SimpleNamespace(display=":none")
            cur_x = cur_y = 0

            def seek_pointer(s, x, y):
                calls.append(("seek", x, y))
                s.cur_x, s.cur_y = x - drift[0], y - drift[1]
                return True

            def home_pointer(s):
                calls.append(("home",))

            def _host_step_to(s, x, y, step=2):
                calls.append(("step", x, y, step))
                s.cur_x, s.cur_y = x, y

            def drain(s, *a, **k):
                pass

            def save_report(s, *a):
                pass

            def close(s):
                pass

        def xdo(display, *args):
            calls.append((args[0], self.m.s.cur_x + drift[0], self.m.s.cur_y + drift[1]))

        saved = E.xdo
        E.xdo = xdo
        self.addCleanup(setattr, E, "xdo", saved)
        self.m = machines.Copland(Path(td.name), Path(td.name) / "none.img")
        self.m.s = Session()

    def test_menu_choice_never_searches_while_held(self):
        self.m.click(182, 40, "down")
        self.m.click(200, 148, "down")          # move to the item
        self.m.click(200, 148, "up")            # release where it is
        self.assertEqual(self.calls, [("seek", 182, 40), ("mousedown", 182, 40),
                                      ("step", 185, 125, 2), ("mouseup", 200, 148)])

    def test_up_elsewhere_moves_relative_then_releases(self):
        self.m.click(322, 97, "down")
        self.m.click(252, 144, "up")
        self.assertEqual(self.calls, [("seek", 322, 97), ("mousedown", 322, 97),
                                      ("step", 237, 121, 2), ("mouseup", 252, 144)])
        del self.calls[:]
        self.m.click(100, 100)                  # released: a click searches again
        self.assertEqual(self.calls[0], ("seek", 100, 100))

    def test_up_without_down_searches_as_before(self):
        self.m.click(52, 40, "up")
        self.assertEqual(self.calls, [("seek", 52, 40), ("mouseup", 52, 40)])

    def test_other_steps_are_refused_while_held(self):
        self.m.click(52, 40, "down")
        del self.calls[:]
        for how in ("click", "double", "arrow", "home", "move"):
            with self.assertRaisesRegex(RuntimeError, "still held"):
                self.m.click(300, 300, how)
        with self.assertRaisesRegex(RuntimeError, "still held"):
            self.m.drag(1, 40, 2, 40)
        with self.assertRaisesRegex(RuntimeError, "still held"):
            self.m._seek(300, 300)
        with self.assertRaisesRegex(RuntimeError, "out of the window"):
            self.m.click(0, 0, "up")
        self.assertEqual(self.calls, [])
        self.m.shutdown()                       # ends the hold with the emulator
        self.m.click(100, 100)
        self.assertEqual(self.calls[0], ("seek", 100, 100))

    def test_target_off_the_screen_is_refused_before_anything_moves(self):
        for x, y in ((640, 10), (10, 480), (-1, 10), (10, -1)):
            for how in ("click", "double", "down", "up", "home", "arrow", "move"):
                with self.subTest(x=x, y=y, how=how), self.assertRaises(ValueError):
                    self.m.click(x, y, how)
            with self.subTest(x=x, y=y, how="drag"), self.assertRaises(ValueError):
                self.m.drag(10, 10, x, y)
        self.assertEqual(self.calls, [])

    def test_session_pointer_moves_refuse_a_target_off_the_screen(self):
        import types

        import copland_stress_env as E
        s = types.SimpleNamespace(wid="", cur_x=0, cur_y=0, cfg=types.SimpleNamespace(display=":none"))
        for call in (lambda: E.CoplandStressSession.move_to(s, 700, 10), lambda: E.CoplandStressSession.seek_pointer(s, 10, 500),
                     lambda: E.CoplandStressSession.drag_menu(s, 10, 10, 10, 480), lambda: E.CoplandStressSession.menu_select(s, 10, 600)):
            with self.assertRaises(ValueError):
                call()
class StressPanelTests(unittest.TestCase):
    """A stress step whose control panel did not open is not SURVIVED."""

    def test_stress_10_fails_when_the_panel_does_not_open(self):
        from unittest import mock

        sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
        import run_b2s_phase2_stress as phase2

        for opened, want in ((False, "PANEL_NOT_OPENED"), (True, "SURVIVED")):
            session = mock.MagicMock()
            session.events, session.fb_faults, session.run_dir = [], [], "run"
            session.verdict.return_value = ("SURVIVED", [])
            session.open_sounds_monitors.return_value = opened
            session.save_report.return_value = "report"
            with mock.patch.object(phase2, "CoplandStressSession", return_value=session), \
                    mock.patch.object(phase2, "StressEnvConfig"):
                result = phase2.run_stress_10_ot_control_panels_storm()
            step = [s for s in result["steps"] if s["step"] == "Concurrent_Monitors_AppleTalk"][0]
            self.assertEqual((result["verdict"], step["verdict"]), (want, want))


class FollowSuiteTests(unittest.TestCase):
    """run_cst.follow_suite (2026-12-31): the CST-15 alert check drains, so events arrive while the list is
    being walked; SUITE END among them must not be skipped."""

    def test_events_arriving_during_the_alert_check_are_each_seen_once(self):
        from unittest import mock

        def line(msg):
            return ev("0x0451", msg)

        class Session:
            def __init__(s):
                s.events, s.batches = [], [[line(run_cst.ALERT_MARKER)],
                                           [line("[CST] CST-15 RESULT PASS"), line("[CST] SUITE END pass=13")]]

            def drain(s, *a, **k):
                time.sleep(0.01)
                if s.batches:
                    s.events.extend(s.batches.pop(0))

        def check(s):
            s.drain(5.0)
            return {"verdict": "PASS"}

        s, logged = Session(), []
        with mock.patch.object(run_cst, "check_cst15_alert", side_effect=check) as chk, \
                mock.patch.object(run_cst, "log", logged.append):
            suite_end, alert = run_cst.follow_suite(s, 0.5)
        self.assertTrue(suite_end)
        self.assertEqual(alert, {"verdict": "PASS"})
        self.assertEqual(chk.call_count, 1)
        self.assertEqual(logged, [f"OS  {e['msg']}" for e in s.events])


class EventMemoryTests(unittest.TestCase):
    """copland_stress_env (2026-12-31): the event list stays small under a flood of recovered faults (0x044d),
    with nothing dropped, and an unexpected fault keeps its full detail."""

    def setUp(self):
        import tempfile
        from unittest import mock
        sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
        import copland_stress_env as E
        self.E = E
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        override = mock.patch.dict(E.RUNTIME_OVERRIDES, {}, clear=True)
        override.start()
        self.addCleanup(override.stop)

    def session(self, decline=True):
        cfg = self.E.StressEnvConfig(run_name="mem", env_root=self.root, decline_task_exceptions=decline,
                                     auto_continue_llnub=True)
        s = self.E.CoplandStressSession(cfg)
        s.replies = 0

        def send(data, delay=0.003):
            s.replies += 1

        s.send_bytes = send
        return s

    @staticmethod
    def frame(seq, ptype, body=b""):
        import struct
        return struct.pack(">HH", seq & 0xFFFF, ptype) + body

    def fault(self, i):
        import struct
        return self.frame((2 * i + 1) & 0xFFFF, 0x044D, struct.pack(">IHI", 0x00070000, 3, i) + bytes(172))   # 186 bytes

    def message(self, seq, text):
        return self.frame(seq, 0x0451, bytes(20) + text.encode() + b"\0")

    def feed(self, s, pay):
        s._handle_llnub_frame(len(pay), pay)

    def test_many_recovered_faults_stay_bounded_and_keep_order(self):
        import json
        import tracemalloc
        n = 120000
        s = self.session()
        tracemalloc.start()
        try:
            for i in range(n):
                self.feed(s, self.fault(i))
            used, _ = tracemalloc.get_traced_memory()
        finally:
            tracemalloc.stop()
        self.assertLess(used, 250 * 1024 * 1024)
        self.assertEqual(len(s.events), n)
        limit = self.E.EVENT_044D_DETAIL
        self.assertIn("decoded_044d", s.events[limit - 1])
        last = s.events[-1]
        self.assertTrue(last["compact"])
        self.assertEqual(self.E.decode_044d_exception(bytes.fromhex(last["raw_hex"])),
                         self.E.decode_044d_exception(self.fault(n - 1)))
        self.assertEqual((last["exc_vector"], last["sub_code"], last["len"]), ("0x0003", f"0x{n - 1:08x}", 186))
        self.assertEqual(s.replies, 2 * n)
        c = run_cst.classify(s.events)
        self.assertEqual((c["task_halts_reported"], c["task_halts_declined"], c["unexpected"]), (n, n, []))
        report = json.loads(s.save_report().read_text(encoding="utf-8"))
        self.assertEqual(report["events_stored_compactly"], n - limit)
        self.assertEqual((len(report["events"]), report["fault_count"]), (n, n))
        self.assertEqual(report["verdict"], "FATAL_EXCEPTION")

    def test_unexpected_fault_after_the_limit_has_full_detail(self):
        s = self.session()
        limit, context = self.E.EVENT_044D_DETAIL, self.E.EVENT_044D_CONTEXT
        for i in range(limit + 100):
            self.feed(s, self.fault(i))
        self.feed(s, self.message(9001, "Unhandled task exception at 0x2, task 'CSTs', type kAccessException"))
        halt = s.events[-2]
        self.assertEqual(halt["decoded_044d"], self.E.decode_044d_exception(self.fault(limit + 99)))
        self.assertNotIn("compact", halt)
        self.assertEqual(sum(1 for e in s.events if e.get("compact")), 100 - context)
        self.assertEqual(len(run_cst.classify(s.events)["unexpected"]), 1)

    def test_faults_not_passed_to_the_task_keep_full_detail(self):
        s = self.session(decline=False)
        for i in range(self.E.EVENT_044D_DETAIL + 50):
            self.feed(s, self.fault(i))
        self.assertTrue(all("decoded_044d" in e for e in s.events))

    def test_classification_is_the_same_with_and_without_compaction(self):
        from unittest import mock
        frames = [self.message(2, "[CST] CST-10 BEGIN x"), self.fault(1), self.fault(1), self.fault(2),
                  self.message(8, "[CST] EXPECT unhandled-task-exception task='CSTs' (stack overflow)"),
                  self.fault(5), self.message(12, "Unhandled task exception at 0x1, task 'CSTs', type k"),
                  self.message(14, "[CST] EXPECT-END"), self.fault(8),
                  self.message(18, "Unhandled task exception at 0x2, task 'CSTs', type kAccessException"),
                  self.message(20, "some other nub text")]
        results = []
        for limit in (0, 1000):
            with mock.patch.object(self.E, "EVENT_044D_DETAIL", limit):
                s = self.session()
                for pay in frames:
                    self.feed(s, pay)
            cls = run_cst.classify(s.events)
            verdict, faults = s.verdict()
            results.append((cls, verdict, [(f["type_hex"], f.get("seq")) for f in faults], s.replies,
                            [bool(e.get("duplicate")) for e in s.events]))
        self.assertEqual(results[0], results[1])
        self.assertEqual(results[0][0]["task_halts_reported"], 4)


class AlertDismissTests(unittest.TestCase):
    """check_cst15_alert (2026-12-31): up to three clicks on OK; PASS only if the alert was shown and is gone."""

    def check(self, gone_after):
        import tempfile
        from unittest import mock
        from PIL import Image
        with tempfile.TemporaryDirectory() as td:
            clicks = []

            class Session:
                def snapshot(s, name):
                    p = Path(td) / f"{name}.png"
                    Image.new("RGB", (8, 8)).save(p)
                    return p

                def seek_click(s, x, y, wait=0.0):
                    clicks.append((x, y))

            def find(frame, tmpl):
                return None if len(clicks) >= gone_after else (10, 20)

            with mock.patch.object(run_cst, "_find_template", find), mock.patch.object(run_cst, "log"):
                return run_cst.check_cst15_alert(Session()), len(clicks)

    @unittest.skipUnless(__import__("importlib.util").util.find_spec("PIL"), "Pillow not installed")
    def test_tries(self):
        for gone_after, tries, verdict in ((1, 1, "PASS"), (3, 3, "PASS"), (4, 3, "FAIL")):
            with self.subTest(gone_after=gone_after):
                out, clicks = self.check(gone_after)
                self.assertEqual((out["dismiss_tries"], clicks, out["verdict"]), (tries, tries, verdict))


class SeekLostCursorTests(unittest.TestCase):
    """CoplandStressSession.seek_pointer when the cursor is not found near the host pointer (2026-12-31)."""

    def seek(self, finds, **kw):
        E = run_cst.E
        calls = []

        class Session(E.CoplandStressSession):
            def __init__(s):
                s.wid, s.cur_x, s.cur_y = "1", 0, 0

            def move_to(s, x, y, step=4):
                calls.append("move")
                s.cur_x, s.cur_y = x, y

            def locate_cursor(s, nudge=6, radius=100):
                calls.append(("locate", radius))
                return finds.pop(0) if finds else None

            def home_pointer(s):
                calls.append("home")

            def drain(s, sec=0.5, stop_pat=None, handle_llnub=True):
                calls.append("wait")

            def _host_step_to(s, x, y, step=2):
                calls.append("step")
                s.cur_x, s.cur_y = x, y

        return Session().seek_pointer(465, 171, **kw), calls

    def test_found_at_once_does_nothing_extra(self):
        self.assertEqual(self.seek([(465, 171)]), (True, ["move", ("locate", 100)]))

    def test_far_cursor_is_found_by_the_whole_screen_search(self):
        ok, calls = self.seek([None, (385, 211), (465, 171)])
        self.assertTrue(ok)
        self.assertEqual(calls, ["move", ("locate", 100), "wait", ("locate", 640), "step", "wait", ("locate", 100)])

    def test_rehomes_when_the_whole_screen_search_fails_too(self):
        ok, calls = self.seek([None, None, (465, 171)])
        self.assertTrue(ok)
        self.assertEqual(calls, ["move", ("locate", 100), "wait", ("locate", 640), "home", "move", ("locate", 100)])

    def test_gives_up_only_after_all_tries(self):
        ok, calls = self.seek([], max_iter=3)
        self.assertFalse(ok)
        self.assertEqual(calls.count("home"), 3)


class ParallelEmulatorTests(unittest.TestCase):
    """Parallel emulators (2026-12-21): display from COPLAND_EMU_DISPLAY, unique run directories, exact Xvfb match."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
        import copland_stress_env
        cls.E = copland_stress_env

    def setUp(self):
        import os
        self.saved = os.environ.pop("COPLAND_EMU_DISPLAY", None)
        self.E.RUNTIME_OVERRIDES.clear()

    def tearDown(self):
        import os
        os.environ.pop("COPLAND_EMU_DISPLAY", None)
        if self.saved is not None:
            os.environ["COPLAND_EMU_DISPLAY"] = self.saved

    def test_display_default_env_and_explicit(self):
        import os
        self.assertEqual(self.E.StressEnvConfig(run_name="t").display, ":45")
        os.environ["COPLAND_EMU_DISPLAY"] = ":52"
        self.assertEqual(self.E.StressEnvConfig(run_name="t").display, ":52")
        self.assertEqual(self.E.StressEnvConfig(run_name="t", display=":47").display, ":47")
        cfg = self.E.StressEnvConfig(run_name="t")
        cfg.display = ":46"          # a runner that sets it afterwards wins over the environment
        self.assertEqual(cfg.display, ":46")
        os.environ["COPLAND_EMU_DISPLAY"] = ""
        self.assertEqual(self.E.StressEnvConfig(run_name="t").display, ":45")

    def test_run_dirs_unique_in_the_same_second(self):
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            cfg = self.E.StressEnvConfig(run_name="same", env_root=Path(td))
            a, b, c = (self.E.CoplandStressSession(cfg) for _ in range(3))
            self.assertEqual(len({a.run_dir, b.run_dir, c.run_dir}), 3)
            self.assertTrue(all(x.run_dir.is_dir() for x in (a, b, c)))
            self.assertEqual(a.bmp_path, a.run_dir / "frame.bmp")

    def test_emulator_frame_env_detection(self):
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            new, old = Path(td) / "new", Path(td) / "old"
            new.write_bytes(b"\x7fELF....COPLAND_FRAME_BMP\0....")
            old.write_bytes(b"\x7fELF....nothing here....")
            self.assertTrue(self.E.emulator_supports_frame_env(new))
            self.assertFalse(self.E.emulator_supports_frame_env(old))
            self.assertFalse(self.E.emulator_supports_frame_env(Path(td) / "missing"))

    def test_xvfb_lookup_is_exact(self):
        # no Xvfb runs for these display numbers; ":5" must never be answered by a ":50" process
        self.assertEqual(self.E._xvfb_pids(":59"), [])
        with self.assertRaises(ValueError):
            self.E.ensure_xvfb("not-a-display")


class RunnerOptionTests(unittest.TestCase):
    """--runner (2026-12-21): the in-guest runner to install; default build/cst/CSTRunner.bin; no boot here."""

    def _prepare(self, runner):
        from unittest import mock
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            with mock.patch.object(run_cst, "hfs_install") as hi:
                if runner is None:
                    run_cst.prepare_image(Path(td) / "g.img", Path(td) / "o" / "o.img", None)
                else:
                    run_cst.prepare_image(Path(td) / "g.img", Path(td) / "o" / "o.img", None, runner)
            return hi.call_args[0][3]

    def test_default_runner_path_unchanged(self):
        self.assertEqual(run_cst.DEFAULT_RUNNER, REPO / "build/cst/CSTRunner.bin")
        self.assertEqual(self._prepare(None)[0], REPO / "build/cst/CSTRunner.bin")

    def test_runner_option_is_installed(self):
        r = Path("/x/WSRRunner.bin")
        files = self._prepare(r)
        self.assertEqual(files[0], r)
        self.assertNotIn(REPO / "build/cst/CSTRunner.bin", files)

    def test_missing_runner_refused_before_anything_runs(self):
        import tempfile
        from unittest import mock
        with tempfile.TemporaryDirectory() as td:
            img = Path(td) / "g.img"
            img.write_bytes(b"x")
            with mock.patch.object(run_cst, "build_guest") as bg, mock.patch.object(run_cst, "CoplandStressSession") as cs:
                with self.assertRaises(SystemExit) as cm:
                    run_cst.main(["--image", str(img), "--runner", str(Path(td) / "nope.bin")])
                self.assertEqual(cm.exception.code, 2)
                bg.assert_not_called()
                cs.assert_not_called()


def _have_pil() -> bool:
    import importlib.util
    return importlib.util.find_spec("PIL") is not None


class StressScriptChecksTests(unittest.TestCase):
    """The stress and smoke scripts' picture checks and verdicts (2026-12-24), on small made-up 640x480
    pictures; the numbers are those of the pm7500 runs of 2026-12-24."""

    @classmethod
    def setUpClass(cls):
        sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
        import copland_stress_env
        import run_b2s_standardized_stress
        import smoke_verify_env
        cls.E, cls.S, cls.M = copland_stress_env, run_b2s_standardized_stress, smoke_verify_env

    def setUp(self):
        import tempfile
        self._td = tempfile.TemporaryDirectory()
        self.tmp = Path(self._td.name)
        self.addCleanup(self._td.cleanup)

    def picture(self, name, boxes):
        from PIL import Image, ImageDraw
        im = Image.new("RGB", (640, 480), (220, 220, 220))
        d = ImageDraw.Draw(im)
        for x, y, w, h, colour in boxes:
            d.rectangle((x, y, x + w - 1, y + h - 1), fill=colour)
        im.save(self.tmp / name)
        return self.tmp / name

    @unittest.skipUnless(_have_pil(), "Pillow not installed")
    def test_finder_menu_bar(self):
        black = (0, 0, 0)
        finder = self.picture("f.png", [(42, 4, 22, 10, black), (155, 4, 70, 10, black)])
        pointer = self.picture("p.png", [(42, 4, 22, 10, black), (155, 4, 70, 10, black), (41, 2, 4, 5, black),
                                         (100, 200, 300, 100, black)])
        slideshow = self.picture("g.png", [(42, 4, 22, 10, black), (113, 4, 30, 10, black),
                                           (141, 4, 46, 10, black), (199, 4, 36, 10, black)])
        self.assertTrue(self.E.finder_in_front(finder, finder))
        self.assertTrue(self.E.finder_in_front(finder, pointer))     # the pointer and a window do not matter
        self.assertFalse(self.E.finder_in_front(finder, slideshow))
        self.assertGreater(self.E.finder_menu_difference(finder, slideshow), 0.1)

    @unittest.skipUnless(_have_pil(), "Pillow not installed")
    def test_colour_strip_saturation_ignores_the_slide(self):
        slide = (0, 0, 640, 480, (0, 0, 0))
        grey = self.picture("grey.png", [slide, (143, 223, 140, 15, (128, 128, 128))])
        colour = self.picture("colour.png", [slide, (143, 223, 140, 15, (255, 127, 127))])
        self.assertEqual(self.E.colour_strip_saturation(grey), 0.0)
        self.assertGreater(self.E.colour_strip_saturation(colour), 0.2)
        self.assertLess(self.E.frame_saturation(colour), 0.05)       # what the whole screen said

    @unittest.skipUnless(_have_pil(), "Pillow not installed")
    def test_colour_strip_levels_wants_three_ramps(self):
        def bands(name, colour_of):
            return self.picture(name, [(143 + x, 223 + 5 * b, 1, 5, colour_of(b, x * 255 // 139))
                                       for b in range(3) for x in range(140)])

        def one(band, v):
            return tuple(v if c == band else 0 for c in range(3))

        levels = self.E.colour_strip_levels
        self.assertEqual(levels(bands("colours.png", one)), [140, 140, 140])
        self.assertEqual(levels(bands("greys.png", lambda b, v: (v, v, v))), [140, 140, 140])
        self.assertEqual(levels(bands("steps.png", lambda b, v: one(b, v // 17 * 17))), [16, 16, 16])
        # the mouse pointer over part of one band changes nothing
        pointed = bands("pointer.png", one)
        from PIL import Image, ImageDraw
        im = Image.open(pointed).convert("RGB")
        ImageDraw.Draw(im).rectangle((249, 223, 258, 227), fill=(0, 0, 0))
        im.save(pointed)
        self.assertGreaterEqual(min(levels(pointed)), 10)
        # many colours, but no ramps of one channel: what a coloured picture behind shows
        self.assertEqual(levels(bands("slide.png", lambda b, v: (255, v, 219 - v // 2))), [0, 0, 0])
        self.assertEqual(levels(bands("down.png", lambda b, v: one(b, 255 - v))), [0, 0, 0])
        self.assertEqual(levels(bands("mixed.png", lambda b, v: one(b, v) if b else (v, v, v))), [0, 0, 0])

    @unittest.skipUnless(_have_pil(), "Pillow not installed")
    def test_about_window_empty_or_filled(self):
        black = (0, 0, 0)
        title = (130, 62, 115, 5, black)                              # 575 dark pixels
        empty = self.picture("e.png", [title, (133, 140, 33, 16, black)])      # 528: the scroll bar
        filled = self.picture("a.png", [title, (133, 140, 150, 16, black)])    # 2400: name, memory, list
        self.assertFalse(self.E.about_window_filled(empty))
        self.assertTrue(self.E.about_window_filled(filled))
        self.assertFalse(self.E.about_window_filled(self.picture("none.png", [])))

    def test_verdicts(self):
        step, target = self.S.panel_step_verdict, self.S.target_verdict
        self.assertEqual(step("SURVIVED", True), "SURVIVED")
        self.assertEqual(step("SURVIVED", False), "PANEL_NOT_OPENED")
        self.assertEqual(step("SURVIVED", False, False), "FINDER_NOT_IN_FRONT")
        self.assertEqual(step("FATAL_EXCEPTION", False, False), "FATAL_EXCEPTION")
        self.assertEqual(target("SURVIVED", False), "TARGET_NOT_EXERCISED")
        self.assertEqual(target("SURVIVED", True), "SURVIVED")
        self.assertEqual(target("PANEL_NOT_OPENED", False), "PANEL_NOT_OPENED")

    def test_smoke_counts_only_the_about_assert_as_known(self):
        about = ('Assert Failed, Component\t"txto"\rAssert\t"textObjectListH != 0"\rException\t'
                 '"NIL_TEXT_OBJECT_LIST"\rFile ":TextObjectUtilitiesBlue.c"; Line 172 #')
        events = [{"type_hex": "0x0451", "msg": about}]
        self.M.mark_smoke_known(events)
        self.assertEqual(self.E.classify_llnub_events(events)[0], "SURVIVED")
        self.assertEqual(self.E.classify_llnub_events(events, count_known_benign=True)[0], "DEBUG_ASSERT_HALT")
        other = [{"type_hex": "0x0451", "msg": about.replace("Line 172", "Line 173")}]
        self.M.mark_smoke_known(other)
        self.assertEqual(self.E.classify_llnub_events(events + other)[0], "DEBUG_ASSERT_HALT")
        self.assertIsNone(self.E.known_benign_id(about))              # not in the list the other suites use


if __name__ == "__main__":
    unittest.main(verbosity=1)
