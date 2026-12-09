#!/usr/bin/env python3
"""Synthetic trace whose LLC misses never overlap, to measure the isolated-miss latency L_iso.

A chain of dependent loads (each reads the register the previous load wrote), each to a new 64-byte block, so every
load misses in every cache level and only one LLC miss is outstanding at a time. 200 independent ALU instructions
after each load fill the 128-entry ROB, so the next load cannot even be dispatched until the previous one returns,
and keep IPC above ChampSim's deadlock watchdog. Format: ChampSim input_instr, 64 bytes (same as the MLP baseline's
make_synthetic_traces.py).

Usage: scripts/make_liso_trace.py [output] [loads]   (default synthetic/isolated.champsimtrace.xz, 20000 loads)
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
    out.parent.mkdir(parents=True, exist_ok=True)
    filler = b"".join(pack(0x600000 + 4 * i, [], [], []) for i in range(FILLER))
    with lzma.open(out, "wb", preset=1) as f:
        for i in range(loads):
            f.write(pack(0x400000, [REG_CHAIN], [REG_CHAIN], [BASE + i * BLOCK]))
            f.write(filler)
    print(f"{out}: {loads} dependent loads, {loads * (FILLER + 1)} instructions")


if __name__ == "__main__":
    main()
