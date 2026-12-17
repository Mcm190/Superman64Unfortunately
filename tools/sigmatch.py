#!/usr/bin/env python3
"""Identify library functions (libultra, n_audio, libc...) in the ROM by masked-CRC signatures.

Reads an n64sym-format signature file (sig_v1, MIT-licensed, reference/n64sym/src/builtin_signatures.sig):
    name SIZE CRC_A CRC_B
     .hi16|.lo16|.targ26 RELOC_NAME OFFSET [OFFSET...]
CRC_A = crc32 of first min(8, SIZE) bytes, CRC_B = crc32 of all SIZE bytes, both after masking
relocated fields (low 16 bits for hi16/lo16, low 26 bits for targ26).

Candidate start addresses: every function start in the generated symbol TOML, plus every
address after a `jr $ra` + delay slot (catches boundaries splat merged).

Output (stdout, TSV): vram  name  size  kind   where kind = sig (direct match)
or callee (named via a matched function's .targ26 reloc).

Usage: sigmatch.py ROM SYMS_TOML SIGFILE
"""
import re
import sys
import zlib
from collections import defaultdict

SEGMENTS = [  # (rom_start, rom_end, vram_start) of CPU code
    (0x1000, 0xD4C50, 0x80000400),
    (0xE18C0, 0xF4100, 0x801481E0),
    (0x1CA4F0, 0x1CD588, 0x8026B000),
]
MASK = {".hi16": 0xFFFF0000, ".lo16": 0xFFFF0000, ".targ26": 0xFC000000}


def load_sigs(path):
    sigs, cur = [], None
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        if line[0] == " ":
            kind, name, *offs = line.split()
            cur["relocs"] += [(kind, name, int(off, 16)) for off in offs]
        else:
            name, size, a, b = line.split()
            cur = {"name": name, "size": int(size, 16), "a": int(a, 16), "b": int(b, 16), "relocs": []}
            sigs.append(cur)
    return sigs


def main():
    rom = open(sys.argv[1], "rb").read()
    toml = open(sys.argv[2]).read()
    sigs = load_sigs(sys.argv[3])

    by_a = defaultdict(list)
    for s in sigs:
        by_a[s["a"]].append(s)

    def rom_of(vram):
        for lo, hi, v in SEGMENTS:
            if v <= vram < v + (hi - lo):
                return lo + vram - v
        return None

    starts = {int(m, 16) for m in re.findall(r"vram = (0x[0-9A-F]+), size", toml)}
    for lo, hi, v in SEGMENTS:
        for o in range(lo, hi - 8, 4):
            if rom[o:o + 4] == b"\x03\xe0\x00\x08":
                starts.add(v + o - lo + 8)

    found = {}  # vram -> (name, size, kind)
    for vram in sorted(starts):
        o = rom_of(vram)
        if o is None:
            continue
        w0 = int.from_bytes(rom[o:o + 4], "big")
        w1 = int.from_bytes(rom[o + 4:o + 8], "big")
        cands = []
        for m0 in (0xFFFFFFFF, 0xFFFF0000, 0xFC000000):
            for m1 in (0xFFFFFFFF, 0xFFFF0000, 0xFC000000):
                head = (w0 & m0).to_bytes(4, "big") + (w1 & m1).to_bytes(4, "big")
                cands += by_a.get(zlib.crc32(head), [])
                cands += by_a.get(zlib.crc32(head[:4]), [])
        best = None
        for s in {id(c): c for c in cands}.values():
            body = bytearray(rom[o:o + s["size"]])
            if len(body) < s["size"]:
                continue
            for kind, _, off in s["relocs"]:
                word = int.from_bytes(body[off:off + 4], "big") & MASK[kind]
                body[off:off + 4] = word.to_bytes(4, "big")
            if zlib.crc32(bytes(body[:min(8, s["size"])])) != s["a"]:
                continue
            if zlib.crc32(bytes(body)) == s["b"]:
                if best is None or s["size"] > best["size"]:
                    best = s
        if best:
            found[vram] = (best["name"], best["size"], "sig")
            # name callees via jal relocs
            for kind, name, off in best["relocs"]:
                if kind != ".targ26" or "_text_" in name:
                    continue
                word = int.from_bytes(rom[o + off:o + off + 4], "big")
                if word >> 26 == 3:
                    tgt = 0x80000000 | ((word & 0x3FFFFFF) << 2)
                    found.setdefault(tgt, (name, 0, "callee"))

    for vram in sorted(found):
        name, size, kind = found[vram]
        print(f"{vram:08X}\t{name}\t0x{size:X}\t{kind}")


if __name__ == "__main__":
    main()
