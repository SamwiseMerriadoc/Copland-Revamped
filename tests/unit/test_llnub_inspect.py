#!/usr/bin/env python3
"""
test_llnub_inspect.py — asset-free tests for tests/b2s_stress_env/llnub_inspect.py: request /
reply matching by sequence number, request encodings, and the PowerPC back-chain walk, against a
fake TLLNub on a socket pair.
"""
import socket
import struct
import sys
import threading
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tests/b2s_stress_env"))
import copland_stress_env as E  # noqa: E402
import llnub_inspect as L  # noqa: E402


class FakeSession:
    def __init__(self, sock):
        self.sock = sock
        self.llnub_buf = bytearray()

    def send_bytes(self, data, delay=0.0):
        self.sock.setblocking(True)
        self.sock.sendall(data)
        self.sock.setblocking(False)


class FakeNub(threading.Thread):
    """Answers 102/201/210 like D11E4 TLLNub, from a tiny memory image."""

    def __init__(self, sock, regs, mem):
        super().__init__(daemon=True)
        self.sock, self.regs, self.mem = sock, regs, mem
        self.requests = []

    def reply(self, seq, rtype, result, args):
        self.sock.sendall(E.llnub_frame(seq, rtype, struct.pack(">h", result) + args))

    def run(self):
        buf = bytearray()
        while True:
            try:
                c = self.sock.recv(4096)
            except OSError:
                return
            if not c:
                return
            buf.extend(c)
            for _h, _d, _n, pay in E.parse_llnub_frames(buf):
                seq, op = struct.unpack(">HH", pay[:4])
                body = pay[4:]
                self.requests.append((seq, op, body))
                if op == L.OP_READ_REGISTERS:
                    first, last = struct.unpack(">hh", body[20:24])
                    data = b"".join(struct.pack(">I", self.regs[i]) for i in range(first, last + 1))
                    self.reply(seq, L.REPLY_READ_REGISTERS, 0, struct.pack(">hh", first, last) + data)
                elif op == L.OP_READ_MEMORY:
                    addr, cnt = struct.unpack(">IH", body[16:22])
                    data = b"".join(struct.pack(">I", self.mem.get(addr + o, 0)) for o in range(0, cnt, 4))
                    self.reply(seq, L.REPLY_READ_MEMORY, 0, struct.pack(">H", len(data)) + data)
                elif op == L.OP_CURRENT_PROCESS:
                    self.reply(seq, 0x0578, 0, bytes(16))
                elif op == L.OP_FIND_EMBEDDED_SYMBOL:
                    addr = struct.unpack(">I", body[16:20])[0]
                    name = f"fn_{addr:08x}".encode()
                    self.reply(seq, L.REPLY_FIND_EMBEDDED_SYMBOL, 0,
                               struct.pack(">II", addr & ~0xFF, addr) + struct.pack(">H", len(name)) + name)


class LLNubInspectTests(unittest.TestCase):
    def setUp(self):
        host, guest = socket.socketpair()
        host.setblocking(False)
        regs = [0] * 0x26
        regs[1] = 0x1000          # r1
        regs[0x20] = 0xC010C348   # a special register that looks like a PC
        mem = {0x1000: 0x1100, 0x1008: 0x11111111,   # frame 0
               0x1100: 0x1200, 0x1108: 0x22222222,   # frame 1
               0x1200: 0x0, 0x1208: 0x33333333}      # frame 2 (end of chain)
        self.nub = FakeNub(guest, regs, mem)
        self.nub.start()
        self.session = FakeSession(host)
        self.host, self.guest = host, guest

    def tearDown(self):
        self.host.close()
        self.guest.close()

    def test_request_sequence_numbers_are_fresh_and_even(self):
        ins = L.NubInspector(self.session)
        ins.read_registers(0, 1)
        ins.read_registers(0, 1)
        seqs = [s for s, _op, _b in self.nub.requests]
        self.assertEqual(len(set(seqs)), 2)
        self.assertTrue(all(s % 2 == 0 for s in seqs))

    def test_backtrace_walks_back_chain_and_names_return_addresses(self):
        bt = L.NubInspector(self.session).backtrace(L.ZERO_PROCESS)
        self.assertEqual(bt["gpr"][1], "0x00001000")
        self.assertEqual([f["sp"] for f in bt["frames"]], ["0x00001000", "0x00001100", "0x00001200"])
        self.assertEqual(bt["frames"][1]["saved_lr_in_frame"], "0x22222222")
        self.assertEqual(bt["frames"][1]["symbol"]["name"], "fn_22222222")
        self.assertEqual(bt["spr_symbols"]["0x20"]["name"], "fn_c010c348")

    def test_request_encodings_match_kernelcore_formats(self):
        ins = L.NubInspector(self.session)
        ins.read_memory(b"P" * 16, 0x1234, 12)
        ins.symbol(b"P" * 16, 0x5678)
        (_s1, op1, b1), (_s2, op2, b2) = self.nub.requests
        self.assertEqual((op1, len(b1)), (201, 16 + 4 + 2 + 2))   # {LLD}LWW
        self.assertEqual((op2, len(b2)), (210, 16 + 4 + 2))       # {LLD}LW
        self.assertEqual(b2[-2:], b"\x00\x01")                     # PowerPC lookup


class KnownBenignPrintfTests(unittest.TestCase):
    # Verbatim 0x0451 texts from STRESS-07 runs 20261130_171500 / _181459 / _185648 (pm7500).
    HDR = 'Assert Failed, Component\t"?*?*"\rAssert\t'
    BENIGN = {
        "about to adjust": "DM_RedrawAll-about-to-adjust",
        HDR + '"!EmptyRgn(rgnToUpdate)"\rException\t"exception_PostUpdateEvent_rgnToUpdate"\r'
        'File ":Source:WindowEvents.c"; Line 976 #': "WindowEvents.c-976-empty-update-rgn",
        HDR + '"false"\rFile ":CoreClassicButtons.c"; Line 590 #': "CoreClassicButtons.c-590-hilite-1",
    }
    REAL = [
        HDR + '"result == noErr"\rException\t"exception_DefaultNudgeWindowHandler_GetProcessInformation"\r'
        'File ":Source:WindowNudging.c"; Line 685 #',
        HDR + '"result == noErr"\rException\t"exception_DefaultNudgeWindowHandler_AEGetParamPtr_kAEBoundingRegion"\r'
        'File ":Source:WindowNudging.c"; Line 708 #',
        HDR + '"false"\rFile ":CoreClassicButtons.c"; Line 591 #',
        "about to adjust the clock",
    ]

    def test_triaged_messages_match(self):
        for msg, bid in self.BENIGN.items():
            self.assertEqual(E.known_benign_id(msg), bid)

    def test_other_asserts_do_not_match(self):
        for msg in self.REAL:
            self.assertIsNone(E.known_benign_id(msg))

    def test_classifier_ignores_known_benign_unless_asked(self):
        ev = [{"type_hex": "0x0451", "msg": "about to adjust", "known_benign": "DM_RedrawAll-about-to-adjust"}]
        self.assertEqual(E.classify_llnub_events(ev)[0], "SURVIVED")
        self.assertEqual(E.classify_llnub_events(ev, count_known_benign=True)[0], "DEBUG_ASSERT_HALT")
        ev.append({"type_hex": "0x0451", "msg": self.REAL[0]})
        self.assertEqual(E.classify_llnub_events(ev)[0], "DEBUG_ASSERT_HALT")


if __name__ == "__main__":
    unittest.main(verbosity=1)
