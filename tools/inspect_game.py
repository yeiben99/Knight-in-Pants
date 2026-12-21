"""Mach-O tables for the ARMv7 game engine in version 1.00.04 only."""

import bisect
import struct

import capstone as c
from ipas import executable

b = executable(2)
d = b"\0" * 4096 + b


def u(a):
    return struct.unpack_from("<I", d, a)[0]


# LC_FUNCTION_STARTS encodes delta addresses using ULEB128.
starts = []
a = 4096
delta = shift = 0
for v in b[0xD5830:0xD6930]:
    delta |= (v & 127) << shift
    if v >= 128:
        shift += 7
        continue
    if delta == 0:
        break
    a += delta
    starts.append(a & ~1)
    delta = shift = 0
md = c.Cs(c.CS_ARCH_ARM, c.CS_MODE_THUMB)
md.skipdata = True


def show(a, end=0):
    for x, s, m, o in md.disasm_lite(d[a : end or starts[bisect.bisect(starts, a)]], a):
        print(f"{x:x} {m:7} {o}")


stubs = {}
for i in range(263):
    idx = u(0xD9724 + i * 4)
    pos = 0xDA3A8 + u(0xD82C0 + idx * 12)
    stubs[0xB2BE4 + 4 * i] = d[pos : d.find(b"\0", pos)].decode()
# LC_DATA_IN_CODE marks literal pools and switch tables.
ranges = {}
for i in range(0xD6938, 0xD6938 + 0x988, 8):
    a, n, k = struct.unpack_from("<IHH", b, i)
    ranges[a + 4096] = n, k


def code(lo, hi):
    for addr, (n, k) in sorted(ranges.items()):
        if lo <= addr < hi:
            yield from md.disasm_lite(d[lo:addr], lo)
            lo = addr + (n + 1) // 2 * 2
    yield from md.disasm_lite(d[lo:hi], lo)


def wanted(f):
    return 0x3208 <= f < 0x3C298 or 0x74398 <= f < 0x7C6D4 or 0x60444 <= f < 0x618FC


def listing():
    for f, g in zip(starts, starts[1:]):
        if wanted(f):
            yield from code(f, g)


ranges.update(
    {
        0x746C8: (16, 3),
        0x750CA: (16, 3),
        0x76606: (4, 2),
        0x7660A: (2, 1),
        0x7A048: (6, 2),
    }
)

# This statically linked graphics library also has unmarked PC-relative constants.
for f, g in zip(starts, starts[1:]):
    if not 0x74398 <= f < 0x7C6D4:
        continue
    for x, s, m, o in list(code(f, g)):
        if m.startswith("ldr") and "[pc, #" in o:
            p = (x + 4 & ~3) + int(o.split("#")[1].split("]")[0], 0)
            if f <= p < g:
                ranges[p] = (4, 1)
if __name__ == "__main__":
    print(len(starts), "functions")
    show(0x31AC)
