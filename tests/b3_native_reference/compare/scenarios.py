"""scenarios.py — recipes for the B3 comparison scenarios (plan B3-NATIVE-CMP-01 §5).

A recipe is a list of steps run identically on every machine (machines.py):
  ("open", [path components]) ("key", "cmd+q") ("text", "...") ("click", x, y) ("drag", x1, y1, x2, y2)
  ("wiggle",) ("wait", s) ("settle", max_s, polls) ("shot", "name")
Type-select names are kept short: on the slower emulators a long name times out part-way and the tail
selects a different item. Coordinates are guest pixels on the 640x480 screen; the programs place their dialogs identically on all three
machines. The first-launch actions are the ones used for the §3 baseline (recovered from that session's
commands): dialogs are answered identically ("B3 Reference", registration "Never", "Don't Save").
"""
from __future__ import annotations

TP = ["<HD>", "Test Programs"]

# A-01 (first launch) and A-02 (second launch: preferences already written) per program
PROGRAMS: dict[str, dict] = {
    "cw": {"name": "ClarisWorks 4.0", "open": ["<HD>", "ClarisWorks 4", "ClarisWorks"],
           "first": [("shot", "launch"), ("text", "B3 Reference"), ("click", 488, 325), ("settle", 90, 3),
                     ("shot", "registration"), ("click", 383, 331), ("settle", 60, 2), ("shot", "newdoc_dialog"),
                     ("key", "ret"), ("settle", 60, 2), ("text", "Copland B3 68K reference test."), ("settle", 10, 1),
                     ("shot", "typed"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "quit_prompt"),
                     ("click", 243, 179), ("settle", 30, 2), ("shot", "closed")],
           "again": [("shot", "launch"), ("key", "ret"), ("settle", 60, 2), ("text", "Second launch."),
                     ("settle", 10, 1), ("shot", "typed"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "quit_prompt"),
                     ("click", 243, 179), ("settle", 30, 2), ("shot", "closed")]},
    "hc": {"name": "HyperCard 2.3", "open": ["<HD>", "HyperCard 2", "HyperCard"],
           "first": [("shot", "launch"), ("key", "cmd+3"), ("settle", 30, 2), ("shot", "nextcard"),
                     ("key", "cmd+q"), ("settle", 30, 2), ("shot", "closed")]},
    "mdp": {"name": "MacDraw Pro 1.5", "open": ["<HD>", "MacDraw Pro F", "MacDraw Pro"],
            # 2026-12-03 (owner): click the Name field before typing (Copland's dialog has no initial caret;
            # see the ledger) and let the splash close by itself instead of clicking it.
            "first": [("shot", "launch"), ("click", 410, 192), ("text", "B3 Reference"), ("wait", 2), ("click", 489, 334, "arrow"), ("wait", 20), ("settle", 90, 3),
                      ("shot", "document"), ("click", 15, 103), ("drag", 150, 150, 300, 250), ("settle", 20, 1),
                      ("shot", "rectangle"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "quit_prompt"),
                      ("click", 219, 219), ("settle", 30, 2), ("shot", "closed")],
            "again": [("shot", "launch"), ("click", 15, 103), ("drag", 150, 150, 300, 250), ("settle", 20, 1),
                      ("shot", "rectangle"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "quit_prompt"),
                      ("click", 219, 219), ("settle", 30, 2), ("shot", "closed")]},
    "disinf": {"name": "Disinfectant 3.7.1", "open": TP + ["Disinfectant", "Disinfectant"],
               "first": [("shot", "launch"), ("key", "cmd+q"), ("settle", 40, 2), ("shot", "closed")]},
    "tt": {"name": "TattleTech 2.84", "open": TP + ["Tattle", "TattleTech 2"],
           "first": [("shot", "launch"), ("key", "cmd+q"), ("settle", 40, 2), ("shot", "closed")]},
    "re": {"name": "ResEdit 2.1.3", "open": TP + ["ResEdit 2", "ResEdit", "ResEdit"],
           "first": [("shot", "launch"), ("click", 320, 240), ("wait", 4), ("shot", "open_dialog"), ("key", "esc"),
                     ("wait", 2), ("key", "cmd+q"), ("settle", 40, 2), ("shot", "closed")]},
    "lem": {"name": "Lemmings 1.5.2", "open": TP + ["Lemmings 1", "Lemmings"],
            "first": [("shot", "launch"), ("click", 140, 350, "arrow"), ("wait", 8), ("shot", "go"), ("click", 140, 350, "arrow"),
                      ("wait", 10), ("shot", "level"), ("key", "cmd+q"), ("wait", 5), ("shot", "quit_prompt"),
                      ("key", "ret"), ("settle", 40, 2), ("shot", "closed")]},
}
ORDER = ["cw", "hc", "mdp", "disinf", "tt", "re", "lem"]
# Dropped by the owner on 2026-12-02: Glider PRO; the classic control panels After Dark and SoundMaster (and A-07).

# ------------------------------------------------------------------------------------------ A-03 .. A-10
# Lemmings clicks use "arrow" (B3 closure pass, 2026-12-07): Copland's plain click is blind and misses under its
# pointer acceleration; the reference tools always seek the arrow cursor, so "arrow" is a plain click there.
# Each scenario: a list of boots; each boot = {"name", "steps", optional "install": [(asset, mac folder, new name)],
# optional "extract": [mac path, ...]} (files read back from the disk after shutdown; the folder may contain "*").
CW_FIRST = [("text", "B3 Reference"), ("click", 488, 325), ("settle", 90, 3), ("click", 383, 331), ("settle", 60, 2),
            ("key", "ret"), ("settle", 60, 2)]                      # personalize -> registration Never -> new WP doc
MDP_FIRST = [("click", 410, 192), ("text", "B3 Reference"), ("wait", 2), ("click", 489, 334, "arrow"), ("wait", 20), ("settle", 90, 3)]
RE_FOLDER = ":Test Programs:ResEdit 2.1.3:ResEdit 2.1.3 ƒ:"
BEP = ["<HD>", "BusErrProbe", "BusErrProbe"]
HC_MSG = ['set the userLevel to 5', 'create stack "HC Roundtrip"', 'doMenu "New Field"',
          'put "Copland B3 round trip HyperCard" into card field 1', 'go home', 'go stack "HC Roundtrip"',
          'put card field 1']


def _msg(lines: list[str]) -> list[tuple]:
    out: list[tuple] = [("key", "cmd+m"), ("wait", 2)]
    for ln in lines:
        out += [("key", "cmd+a"), ("text", ln), ("key", "ret"), ("settle", 30, 2)]
    return out


SCENARIOS: dict[str, list[dict]] = {
    "A-03": [
        {"name": "cw", "steps": [("open", ["<HD>", "ClarisWorks 4", "ClarisWorks"]), *CW_FIRST,
                                 ("text", "Copland B3 round trip ClarisWorks."), ("key", "cmd+s"), ("settle", 30, 2),
                                 ("shot", "cw_save_dialog"), ("text", "CW Roundtrip"), ("key", "ret"), ("settle", 30, 2),
                                 ("key", "cmd+w"), ("settle", 30, 2), ("key", "cmd+o"), ("settle", 30, 2),
                                 ("shot", "cw_open_dialog"), ("text", "CW Roundtrip"), ("key", "ret"), ("settle", 60, 2),
                                 ("shot", "cw_reopened"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "cw_closed")],
         "extract": [":ClarisWorks 4.0 Folder:CW Roundtrip", ":*:CW Roundtrip"]},
        {"name": "mdp", "steps": [("open", ["<HD>", "MacDraw Pro F", "MacDraw Pro"]), *MDP_FIRST,
                                  ("click", 15, 103), ("drag", 150, 150, 300, 250), ("settle", 20, 1), ("key", "cmd+s"),
                                  ("settle", 30, 2), ("shot", "mdp_save_dialog"), ("text", "MDP Roundtrip"), ("key", "ret"),
                                  ("settle", 30, 2), ("key", "cmd+w"), ("settle", 30, 2), ("key", "cmd+o"), ("settle", 30, 2),
                                  ("shot", "mdp_open_dialog"), ("text", "MDP Roundtrip"), ("key", "ret"), ("settle", 60, 2),
                                  ("shot", "mdp_reopened"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "mdp_closed")],
         "extract": [":MacDraw Pro Folder:MDP Roundtrip", ":*:MDP Roundtrip"]},
        {"name": "hc", "steps": [("open", ["<HD>", "HyperCard 2", "HyperCard"]), ("shot", "hc_home"), *_msg(HC_MSG),
                                 ("shot", "hc_reopened_field"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "hc_closed")],
         "extract": [":HyperCard 2.3:HC Roundtrip", ":*:HC Roundtrip"]},
    ],
    "A-04": [
        {"name": "tt", "steps": [("open", TP + ["Tattle", "TattleTech 2"]), ("wait", 60), ("shot", "tt_general"),
                                 ("click", 322, 97, "down"), ("wait", 2), ("shot", "tt_sections"), ("click", 252, 144, "up"),
                                 ("settle", 30, 1), ("shot", "tt_cpus"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "tt_closed")]},
    ],
    "A-05": [
        {"name": "bep", "install": [("busprobe", ":BusErrProbe:", None)],
         "steps": [("open", BEP), ("wait", 30), ("shot", "bep_running"), ("settle", 60, 2), ("shot", "bep_alert"),
                   ("key", "ret"), ("settle", 30, 2), ("shot", "bep_after_ok")],
         "extract": [":BusErrProbe:BusErrProbe Log"]},
    ],
    "A-06": [
        {"name": "re", "install": [("system755", RE_FOLDER, "System Copy")],
         "steps": [("open", TP + ["ResEdit 2", "ResEdit", "ResEdit"]), ("click", 320, 240), ("wait", 4),
                   ("shot", "re_open_dialog"), ("text", "System Copy"), ("key", "ret"), ("settle", 60, 2),
                   ("shot", "re_system_types"), ("text", "STR#"), ("key", "ret"), ("settle", 30, 2), ("shot", "re_str_list"),
                   ("key", "cmd+w"), ("key", "cmd+w"), ("settle", 20, 1), ("key", "cmd+q"), ("settle", 30, 2),
                   ("shot", "re_closed")]},
    ],
    "A-08": [
        {"name": "lem", "steps": [("open", TP + ["Lemmings 1", "Lemmings"]), ("click", 140, 350, "arrow"), ("wait", 8),
                                  ("click", 140, 350, "arrow"), ("wait", 10), ("shot", "lem_t0"), ("wait", 15), ("shot", "lem_t15"),
                                  ("wait", 15), ("shot", "lem_t30"), ("wait", 30), ("shot", "lem_t60"), ("key", "cmd+q"),
                                  ("wait", 5), ("key", "ret"), ("settle", 40, 2), ("shot", "lem_closed")]},
    ],
    "A-09": [
        {"name": "disinf", "steps": [("open", TP + ["Disinfectant", "Disinfectant"]), ("click", 354, 264), ("wait", 20),
                                     ("shot", "disinf_scanning"), ("settle", 1200, 3), ("shot", "disinf_result"),
                                     ("key", "cmd+q"), ("settle", 30, 2), ("shot", "disinf_closed")]},
    ],
    "A-10": [
        {"name": "bep_cw", "install": [("busprobe", ":BusErrProbe:", None)],
         "steps": [("open", BEP), ("wait", 30), ("settle", 60, 2), ("shot", "bep_alert"), ("key", "ret"),
                   ("settle", 30, 2), ("open", ["<HD>", "ClarisWorks 4", "ClarisWorks"]), *CW_FIRST,
                   ("text", "Works after an unexpected quit."), ("settle", 10, 1), ("shot", "cw_typed"), ("key", "cmd+q"),
                   ("settle", 30, 2), ("click", 243, 179), ("settle", 30, 2), ("shot", "cw_closed")]},
    ],
    # ---- dissection probes (not plan scenarios) -------------------------------------------------------
    # X-LP: LaunchProbe (tests/b3_native_reference/launchprobe/) next to Lemmings, HyperCard and ClarisWorks
    # (comparison defects D6, D3, D2); each copy quits by itself after 10 s and leaves "LaunchProbe Log".
    "X-LP": [
        {"name": "lp", "install": [("launchprobe", ":Test Programs:Lemmings 1.5.2:", None),
                                   ("launchprobe", ":HyperCard 2.3:", None),
                                   ("launchprobe", ":ClarisWorks 4.0 Folder:", None)],
         "steps": [("open", TP + ["Lemmings 1", "Lau"]), ("wait", 8), ("shot", "lp_lemmings"), ("settle", 60, 3),
                   ("open", ["<HD>", "HyperCard 2", "Lau"]), ("wait", 8), ("shot", "lp_hypercard"), ("settle", 60, 3),
                   ("open", ["<HD>", "ClarisWorks 4", "Lau"]), ("wait", 8), ("shot", "lp_clarisworks"),
                   ("settle", 60, 3), ("shot", "lp_end")],
         "extract": [":Test Programs:Lemmings 1.5.2:LaunchProbe Log", ":HyperCard 2.3:LaunchProbe Log",
                     ":ClarisWorks 4.0 Folder:LaunchProbe Log"]},
    ],
    # X-MN: pull-down menu drawing (FBB-5 menuProc question): hold each menu open for a screenshot and release on
    # its title (no item chosen).
    "X-MN": [
        {"name": "mn_cw", "steps": [("open", ["<HD>", "ClarisWorks 4", "ClarisWorks"]), *CW_FIRST,
                                    *[s for x, n in ((52, "file"), (89, "edit"), (184, "font"), (263, "style"))
                                      for s in (("click", x, 9, "down"), ("wait", 2), ("shot", f"mn_cw_{n}"),
                                                ("click", x, 9, "up"), ("wait", 2))],
                                    ("key", "cmd+q"), ("settle", 30, 2), ("click", 243, 179), ("settle", 30, 2),
                                    ("shot", "mn_cw_closed")]},
        {"name": "mn_mdp", "steps": [("open", ["<HD>", "MacDraw Pro F", "MacDraw Pro"]), *MDP_FIRST,
                                     *[s for x, n in ((52, "file"), (236, "arrange"), (284, "pen"), (323, "font"))
                                       for s in (("click", x, 9, "down"), ("wait", 2), ("shot", f"mn_mdp_{n}"),
                                                 ("click", x, 9, "up"), ("wait", 2))],
                                     ("key", "cmd+q"), ("settle", 30, 2), ("click", 219, 219), ("settle", 30, 2),
                                     ("shot", "mn_mdp_closed")]},
    ],
    # X-GP: GestaltProbe (tests/b3_native_reference/gestaltprobe/) -- every Gestalt selector's value (D12); quits
    # by itself after 10 s and leaves "GestaltProbe Log".
    "X-GP": [
        {"name": "gp", "install": [("gestaltprobe", ":BusErrProbe:", None)],
         "steps": [("open", ["<HD>", "BusErrProbe", "Gest"]), ("wait", 10), ("shot", "gp_window"),
                   ("settle", 60, 3), ("shot", "gp_end")],
         "extract": [":BusErrProbe:GestaltProbe Log"]},
    ],
    # X-HCQ: what the Finder shows after HyperCard quits (FBB-5 follow-up: blank menu bar, area under HyperCard's
    # window not repainted) -- later, after a desktop click, after a Finder-window click, and with a menu pulled down.
    "X-HCQ": [
        {"name": "hcq", "steps": [("open", ["<HD>", "HyperCard 2", "HyperCard"]), ("shot", "hcq_launch"),
                                  ("key", "cmd+3"), ("settle", 30, 2), ("key", "cmd+q"), ("settle", 30, 2),
                                  ("shot", "hcq_q0"), ("wait", 30), ("shot", "hcq_q30"),
                                  ("click", 400, 420), ("settle", 20, 2), ("shot", "hcq_desk"),
                                  ("click", 200, 34), ("settle", 20, 2), ("shot", "hcq_win"),
                                  ("click", 52, 9, "down"), ("wait", 2), ("shot", "hcq_menu"), ("click", 52, 9, "up"),
                                  ("settle", 20, 2), ("shot", "hcq_end")]},
    ],
    # X-HCQ2: the same without Cmd-3 (launch, then quit at once), as in run 20261205_022946, where the Finder was
    # fully redrawn after HyperCard quit.
    "X-HCQ2": [
        {"name": "hcq2", "steps": [("open", ["<HD>", "HyperCard 2", "HyperCard"]), ("shot", "hcq2_launch"),
                                   ("key", "cmd+q"), ("settle", 30, 2), ("shot", "hcq2_q0"),
                                   ("click", 400, 420), ("settle", 20, 2), ("shot", "hcq2_desk")]},
    ],
    # X-HCQ3: how long the Finder takes to repaint after HyperCard quits (a screenshot every 2 s for 40 s).
    "X-HCQ3": [
        {"name": "hcq3", "steps": [("open", ["<HD>", "HyperCard 2", "HyperCard"]), ("key", "cmd+3"), ("settle", 30, 2),
                                   ("key", "cmd+q"),
                                   *[s for k in range(20) for s in (("wait", 2), ("shot", f"hcq3_t{2 * (k + 1):02d}"))]]},
    ],
    # X-KLAT: input latency in HyperCard (the X-HCQ3 trace showed each key reaching WaitNextEvent ~10 s late):
    # Cmd-3 (next card), Cmd-1 (first card), then a click on the Home stack's next-card arrow, each followed by a
    # screenshot every second for 14 s; the first frame that shows the new card dates the event's delivery.
    "X-KLAT": [
        {"name": "klat", "steps": [("open", ["<HD>", "HyperCard 2", "HyperCard"]), ("settle", 40, 3), ("shot", "klat_base"),
                                   ("key", "cmd+3"), *[s for k in range(14) for s in (("wait", 1), ("shot", f"klat_a{k + 1:02d}"))],
                                   ("key", "cmd+1"), *[s for k in range(14) for s in (("wait", 1), ("shot", f"klat_b{k + 1:02d}"))],
                                   ("click", 555, 386), *[s for k in range(14) for s in (("wait", 1), ("shot", f"klat_c{k + 1:02d}"))],
                                   ("key", "cmd+q"), ("settle", 40, 2), ("shot", "klat_end")]},
    ],
    # X-LEMM: Lemmings' title screen with clicks that do not depend on locating the cursor (A-08's closed-loop
    # seek fails on Lemmings' own cursor and clicks wherever the cursor was left) -- does "Let's Go" start Level 1?
    # The first click waits 45 s: on Copland the title screen is up before Lemmings finishes starting, and its
    # start-up FlushEvents(everyEvent) discarded a click sent at 20 s in some runs (2026-12-06, run 20261206_152147).
    # Clicks use the arrow-shape seek ("arrow"): the open-loop "home" click landed anywhere from the screen centre
    # to "New Level" (whose level-code dialog, DITL 2001, was first misread as a copy check).
    "X-LEMM": [
        {"name": "lemm", "steps": [("open", TP + ["Lemmings 1", "Lemmings"]), ("wait", 45), ("shot", "lemm_a"),
                                   ("click", 140, 350, "arrow"), ("wait", 8), ("shot", "lemm_b"),
                                   ("click", 140, 350, "arrow"), ("wait", 10), ("shot", "lemm_c"),
                                   ("click", 320, 240, "arrow"), ("wait", 15), ("shot", "lemm_d"), ("wait", 30),
                                   ("shot", "lemm_e"), ("key", "cmd+q"), ("wait", 5), ("key", "ret"), ("settle", 40, 2),
                                   ("shot", "lemm_closed")]},
    ],
    # X-TP: the truncate-and-rewrite candidate -- GestaltProbe built with _SetEOF(0) before each log rewrite
    # (_Open, _SetEOF(0), _Write from start, _Close, _FlushVol); the log read back after shutdown.
    "X-TP": [
        {"name": "tp", "install": [("truncprobe", ":BusErrProbe:", None)],
         "steps": [("open", ["<HD>", "BusErrProbe", "Gest"]), ("wait", 10), ("shot", "tp_window"),
                   ("settle", 60, 3), ("shot", "tp_end")],
         "extract": [":BusErrProbe:GestaltProbe Log"]},
    ],
    # X-RSV: a program's re-save of an existing document (truncate-and-rewrite data-loss candidate): ClarisWorks saves
    # a long text as "CW Resave", replaces it with a short one and saves the same document again (Cmd-S, no dialog).
    "X-RSV": [
        {"name": "rsv", "steps": [("open", ["<HD>", "ClarisWorks 4", "ClarisWorks"]), *CW_FIRST,
                                  ("text", "First save. Copland B3 re-save probe, long version of the text. " * 3),
                                  ("key", "cmd+s"), ("settle", 30, 2), ("shot", "rsv_save_dialog"),
                                  ("text", "CW Resave"), ("key", "ret"), ("settle", 30, 2), ("shot", "rsv_saved1"),
                                  ("key", "cmd+a"), ("text", "Second save, short."), ("key", "cmd+s"), ("settle", 30, 2),
                                  ("shot", "rsv_saved2"), ("key", "cmd+q"), ("settle", 30, 2), ("shot", "rsv_closed")],
         "extract": [":ClarisWorks 4.0 Folder:CW Resave", ":*:CW Resave"]},
    ],
    # X-RE2: ResEdit opening a resource file WITHOUT fonts (A-06 control). BusErrProbe is installed next to ResEdit
    # as "Probe Copy" (resource types CODE, SIZE, ...; no FOND/NFNT/sfnt). If ResEdit's type window shows its type
    # names here but not for the 7.5.5 "System Copy" (A-06), the missing text comes from the fonts registered when
    # a file with FONDs is opened (FontObjects FORegisterFontsInFile), not from ResEdit's file access.
    "X-RE2": [
        {"name": "re2", "install": [("busprobe", RE_FOLDER, "Probe Copy")],
         "steps": [("open", TP + ["ResEdit 2", "ResEdit", "ResEdit"]), ("click", 320, 240), ("wait", 4),
                   ("shot", "re2_open_dialog"), ("text", "Probe"), ("key", "ret"), ("settle", 60, 2),
                   ("shot", "re2_types"), ("key", "cmd+w"), ("settle", 20, 1), ("key", "cmd+q"), ("settle", 30, 2),
                   ("shot", "re2_closed")]},
    ],
    # X-TS: the Open dialog's type-select candidate. In ClarisWorks' Open dialog (its folder holds "HTML Primer", the
    # only item starting with H), type "H" three times: at once, after Tab, and after a click in the list's empty
    # area. 7.5.5 selects "HTML Primer" (Open enabled) on the first key; a key that works only after Tab or a click
    # points at keyboard focus, not at the type-select code.
    "X-TS": [
        {"name": "ts", "steps": [("open", ["<HD>", "ClarisWorks 4", "ClarisWorks"]), *CW_FIRST,
                                 ("key", "cmd+o"), ("settle", 30, 2), ("shot", "ts_dialog"),
                                 ("text", "H"), ("wait", 3), ("shot", "ts_h_initial"),
                                 ("key", "tab"), ("wait", 2), ("shot", "ts_tab"),
                                 ("text", "H"), ("wait", 3), ("shot", "ts_h_after_tab"),
                                 ("click", 200, 310), ("wait", 2), ("shot", "ts_clicked"),
                                 ("text", "H"), ("wait", 3), ("shot", "ts_h_after_click"),
                                 ("key", "esc"), ("settle", 30, 2), ("key", "cmd+q"), ("settle", 30, 2),
                                 ("shot", "ts_closed")]},
    ],
    # X-MDPC: MacDraw Pro's personalise dialog answered with Cancel (B3 closure pass, 2026-12-07). On 2026-12-03
    # Cancel pressed through a button focus (Space) crashed 'dPro' (run 20261203_162019); the classic dialog
    # focus fix has since removed button focus, so Cancel is clicked. Then MacDraw is launched again and
    # personalised normally, to show the system is still usable. Cancel uses the arrow-shape seek like MDP_FIRST's OK
    # (2026-12-08): on pmg3dt the frame-difference seek lost the cursor over the dialog's blue Claris panel twice
    # (runs 20261208_111524, 20261208_112619) and the open-loop click brought the Finder forward instead.
    "X-MDPC": [
        {"name": "mdpc", "steps": [("open", ["<HD>", "MacDraw Pro F", "MacDraw Pro"]), ("shot", "mdpc_dialog"),
                                   ("click", 323, 334, "arrow@200,334"), ("settle", 30, 2), ("shot", "mdpc_cancelled"),
                                   ("open", ["<HD>", "MacDraw Pro F", "MacDraw Pro"]), *MDP_FIRST,
                                   ("shot", "mdpc_document"), ("key", "cmd+q"), ("settle", 30, 2),
                                   ("shot", "mdpc_closed")]},
    ],
}
