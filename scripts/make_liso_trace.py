#!/usr/bin/env python3
"""Synthetic traces of LLC misses in groups of k that overlap only within the group.

k = 1 (default): misses never overlap, to measure the isolated-miss latency L_iso.
k > 1: k independent loads issued together, for the M2 cost-meter check (each should cost ~ L_iso / k).

A chain of dependent loads (each reads the register the previous load wrote), each to a new 64-byte block, so every
load misses in every cache level and only one LLC miss is outstanding at a time. 200 independent ALU instructions
after each load fill the 128-entry ROB, so the next load cannot even be dispatched until the previous one returns,
and keep IPC above ChampSim's deadlock watchdog. Format: ChampSim input_instr, 64 bytes (same as the MLP baseline's
make_synthetic_traces.py).

For k > 1 the loads of a group are independent of each other and of earlier groups (registers 1..k, no sources);
the 200 filler instructions after each group are more than the 128-entry ROB, so the next group cannot enter the
window before the previous group's loads retire.

Usage: scripts/make_liso_trace.py [output] [groups] [k]   (default synthetic/isolated.champsimtrace.xz, 20000, 1)
"""
import lzma
import struct
import sys
from pathlib import Path

INSTR = struct.Struct("<QBB2B4B2Q4Q")  # ip, is_branch, taken, 2 dest regs, 4 src regs, 2 dest mem, 4 src mem
REG_CHAIN = 1
FILLER = 200
BASE = 0x10000000
BLOCK = 64


def pack(ip, dest_regs, src_regs, src_mem):
    return INSTR.pack(ip, 0, 0, *(dest_regs + [0] * (2 - len(dest_regs))), *(src_regs + [0] * (4 - len(src_regs))), 0, 0,
                      *(src_mem + [0] * (4 - len(src_mem))))


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "synthetic/isolated.champsimtrace.xz")
    loads = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    k = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    out.parent.mkdir(parents=True, exist_ok=True)
    filler = b"".join(pack(0x600000 + 4 * i, [], [], []) for i in range(FILLER))
    with lzma.open(out, "wb", preset=1) as f:
        for i in range(loads):
            if k == 1:
                f.write(pack(0x400000, [REG_CHAIN], [REG_CHAIN], [BASE + i * BLOCK]))
            else:
                for j in range(k):
                    f.write(pack(0x400000 + 4 * j, [1 + j], [], [BASE + (i * k + j) * BLOCK]))
            f.write(filler)
    print(f"{out}: {loads} groups of {k} loads, {loads * (FILLER + k)} instructions")


if __name__ == "__main__":
    main()
