#!/usr/bin/env python3
"""
llnub_inspect.py — read a halted Copland D11E4 task's context over the Low-Level Nub (TLLNub).

Used to triage debug asserts: while a task sits halted after a 0x0451 PrintfMsg (DebugStr /
DebugAssert), Power Mac Debugger can read its registers and memory and look up symbols before
it sends Continue. This module does the same from the stress harness, so an assert can be traced
back to its caller.

Protocol facts (D11E4 KernelCore SHA-256 8181a099…, VERIFIED by disassembly 2026-11-30):
  * TNubClient::HandlePacket (code+0x456a0) dispatches host requests by packet type through the
    TLLNub vtable: 102 ReadRegisters, 201 ReadMemory, 210 FindEmbeddedSymbol, 300 CurrentProcess,
    311 FindSymbolForAddress (and 105 Continue).
  * Request bodies (format strings in KernelCore data): 102 "L{LLD}WW" (task, process, first reg,
    last reg) -> reply type 0x04b2 "WWF"; 201 "{LLD}LWW" (process, address, count, unused) ->
    0x0514 "F" (count < 0x63f); 210 "{LLD}LW" (process, address, PowerPC flag) -> 0x0516 "LLT".
    Every reply carries a 16-bit result code after the packet type (TReplyPacket::SetResult).
  * Observed on the wire (run 20261130_185101, pm7500): the 0x04b2 register block follows the
    echoed first/last words with no length; the 0x0514 memory block is a 16-bit length + bytes.
    Unreadable memory comes back as 0xEE filler.
  * ReadLLRegs reads the nub's saved exception context and ignores the task/process fields.
    Register numbers: 0..31 GPRs (4 B), 0x20..0x25 special registers (4 B), 0x26..0x45 FPRs (8 B).
  * TNubPacket::WaitForRequest re-sends the cached reply when a request reuses one of the last 8
    sequence numbers, so every request here gets a fresh even sequence number.
"""
from __future__ import annotations

import select
import struct
import time
from typing import Any

OP_READ_REGISTERS = 102
OP_READ_MEMORY = 201
OP_FIND_EMBEDDED_SYMBOL = 210
OP_CURRENT_PROCESS = 300

REPLY_READ_REGISTERS = 0x04B2
REPLY_READ_MEMORY = 0x0514
REPLY_FIND_EMBEDDED_SYMBOL = 0x0516

ZERO_PROCESS = bytes(16)


def parse_0451_header(pay: bytes) -> dict[str, Any]:
    """Split a 0x0451 payload into seq/type, the 22 bytes before the message, and the message."""
    out: dict[str, Any] = {"raw_len": len(pay)}
    if len(pay) >= 27:
        out["hdr_hex"] = pay[4:26].hex()
        # Observed (run 20261130_185358): 6 bytes, then the {LLD} TargetProcessID that op 300
        # CurrentProcess also returns (first word 0x00010009 on pm7500), then the message.
        out["process_id"] = pay[10:26]
    return out


class NubInspector:
    """Synchronous host requests to the TLLNub while a task is halted."""

    def __init__(self, session: Any, seq_base: int = 0x4000) -> None:
        self.s = session
        self._seq = seq_base
        self.log: list[dict[str, Any]] = []

    def _next_seq(self) -> int:
        self._seq = (self._seq + 2) & 0x7FFE or 0x4000
        return self._seq

    def request(self, op: int, body: bytes, timeout: float = 3.0) -> tuple[int, int, bytes] | None:
        """Send one request; return (reply type, result, args bytes) of the seq-matched reply."""
        from copland_stress_env import llnub_frame, parse_llnub_frames

        seq = self._next_seq()
        self.s.send_bytes(llnub_frame(seq, op, body))
        buf = bytearray()
        t0 = time.time()
        while time.time() - t0 < timeout:
            r, _, _ = select.select([self.s.sock], [], [], 0.05)
            if not r:
                continue
            try:
                chunk = self.s.sock.recv(4096)
            except BlockingIOError:
                continue
            if not chunk:
                break
            buf.extend(chunk)
            for _hck, _dck, _dlen, pay in parse_llnub_frames(buf):
                rseq, rtype = struct.unpack(">HH", pay[:4])
                entry = {"op": op, "seq": seq, "reply_seq": rseq, "reply_type": f"0x{rtype:04x}",
                         "hex": pay[:96].hex()}
                if rseq == seq and len(pay) >= 6:
                    result = struct.unpack(">h", pay[4:6])[0]
                    entry["result"] = result
                    self.log.append(entry)
                    self.s.llnub_buf.extend(buf)
                    return rtype, result, pay[6:]
                entry["ignored"] = True
                self.log.append(entry)
        self.s.llnub_buf.extend(buf)
        self.log.append({"op": op, "seq": seq, "timeout": True})
        return None

    def read_registers(self, first: int, last: int) -> bytes | None:
        rep = self.request(OP_READ_REGISTERS, struct.pack(">I", 0) + ZERO_PROCESS + struct.pack(">hh", first, last))
        if not rep or rep[1] != 0 or len(rep[2]) < 4:
            return None
        return rep[2][4:]  # skip echoed first/last words

    def read_memory(self, process: bytes, addr: int, count: int) -> bytes | None:
        rep = self.request(OP_READ_MEMORY, process + struct.pack(">IHH", addr & 0xFFFFFFFF, count, 0))
        if not rep or rep[1] != 0 or len(rep[2]) < 2:
            return None
        n = struct.unpack(">H", rep[2][:2])[0]
        return rep[2][2 : 2 + n]

    def current_process(self) -> bytes | None:
        rep = self.request(OP_CURRENT_PROCESS, b"")
        if not rep or rep[1] != 0 or len(rep[2]) < 16:
            return None
        return rep[2][:16]

    def pick_process(self, candidates: list[bytes], probe_addr: int) -> tuple[bytes, list[dict[str, Any]]]:
        """Return the first process ID whose read of probe_addr is not 0xEE filler."""
        tried = []
        for pid in candidates:
            data = self.read_memory(pid, probe_addr, 8)
            ok = bool(data) and data != b"\xee" * len(data)
            tried.append({"process_id": pid.hex(), "probe": data.hex() if data else None, "ok": ok})
            if ok:
                return pid, tried
        return candidates[0], tried

    def symbol(self, process: bytes, addr: int) -> dict[str, Any] | None:
        rep = self.request(OP_FIND_EMBEDDED_SYMBOL, process + struct.pack(">IH", addr & 0xFFFFFFFF, 1))
        if not rep:
            return None
        rtype, result, args = rep
        out: dict[str, Any] = {"result": result, "args_hex": args[:80].hex()}
        if result == 0 and len(args) >= 9:
            out["start"], out["end_or_offset"] = struct.unpack(">II", args[:8])
            out["name"] = _protocol_string(args[8:])
        return out

    def backtrace(self, process: bytes, max_frames: int = 16) -> dict[str, Any]:
        """Registers + PowerPC back-chain walk + symbol per return address."""
        bt: dict[str, Any] = {"process_id": process.hex()}
        regs = self.read_registers(0, 0x25)
        if regs is None or len(regs) < 0x26 * 4:
            bt["error"] = "ReadRegisters failed"
            return bt
        words = list(struct.unpack(">38I", regs[: 38 * 4]))
        bt["gpr"] = [f"0x{w:08x}" for w in words[:32]]
        bt["spr_0x20_0x25"] = [f"0x{w:08x}" for w in words[32:38]]
        cands = [process, ZERO_PROCESS]
        cur = self.current_process()
        if cur and cur not in cands:
            cands.append(cur)
        process, bt["process_probe"] = self.pick_process(cands, words[1])
        bt["process_id"] = process.hex()
        frames: list[dict[str, Any]] = []
        sp = words[1]
        for _ in range(max_frames):
            if sp == 0 or sp & 3:
                break
            hdr = self.read_memory(process, sp, 12)
            if not hdr or len(hdr) < 12:
                frames.append({"sp": f"0x{sp:08x}", "error": "ReadMemory failed", })
                break
            back, _cr, lr = struct.unpack(">III", hdr[:12])
            frames.append({"sp": f"0x{sp:08x}", "back": f"0x{back:08x}", "saved_lr_in_frame": f"0x{lr:08x}"})
            if back <= sp:
                break
            sp = back
        # PowerPC (AIX/Mac) ABI: a callee stores its return address at 8(r1) *before* stwu, i.e. in
        # its caller's frame header. So 8(sp_k) is the return address into the function that owns
        # frame k; for the innermost frame (k = 0, the halted r1) it may be stale.
        for f in frames:
            lr = int(f.get("saved_lr_in_frame", "0x0"), 16)
            if lr:
                f["symbol"] = self.symbol(process, lr)
        # Locals of the innermost frames (e.g. PushButtonGetIndicatorType keeps hilite at 0x38(r1)).
        for f in frames[:8]:
            if "back" in f:
                sp_k, back_k = int(f["sp"], 16), int(f["back"], 16)
                n = max(0, min(0x80, back_k - sp_k))
                data = self.read_memory(process, sp_k, n) if n else None
                if data:
                    f["frame_hex"] = data.hex()
        bt["frames"] = frames
        for i, w in enumerate(words[32:38]):
            if 0x00001000 < w < 0xFFFF0000:
                bt.setdefault("spr_symbols", {})[f"0x{0x20 + i:02x}"] = self.symbol(process, w)
        return bt


def _protocol_string(b: bytes) -> str:
    """Decode a TProtocolString; tries 16-bit-length, then Pascal, then C string."""
    if len(b) >= 2:
        n = struct.unpack(">H", b[:2])[0]
        if 0 < n <= len(b) - 2 and all(32 <= c < 127 for c in b[2 : 2 + n]):
            return b[2 : 2 + n].decode("latin1")
    if b and 0 < b[0] <= len(b) - 1 and all(32 <= c < 127 for c in b[1 : 1 + b[0]]):
        return b[1 : 1 + b[0]].decode("latin1")
    return b.split(b"\0", 1)[0].decode("latin1", errors="replace")
