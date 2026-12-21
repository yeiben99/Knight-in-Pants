"""Inspect the supplied Gold Knights I US 1.00.08 Mach-O in memory. All addresses are unslid."""

import bisect
import struct
from itertools import pairwise

import capstone as c

from ipas import executable

b = executable(1)
d = bytes(0x4000) + b[:0x88000] + bytes(0xC000)


def u(a):
    return struct.unpack_from("<I", d, a)[0]


def string(a):
    return d[a : d.index(b"\0", a)].decode("utf8", "replace")


starts = []
a, delta, shift = 0x4000, 0, 0
for v in b[0x8CB54:0x8D790]:
    delta |= (v & 127) << shift
    if v >= 128:
        shift += 7
        continue
    if not delta:
        break
    a += delta
    starts.append(a & ~1)
    delta = shift = 0

md = c.Cs(c.CS_ARCH_ARM, c.CS_MODE_THUMB)
md.skipdata = True
sel = {p: string(u(p)) for p in range(0x82E80, 0x83998, 4)}
methods = {}
ivars = {}
for p in range(0x7A528, 0x7A654, 4):
    for cls in [u(p), u(u(p))]:
        ro = u(cls + 16) & ~3
        name = string(u(ro + 16))
        ml = u(ro + 20)
        if ml:
            for t in range(ml + 8, ml + 8 + u(ml + 4) * 12, 12):
                methods[u(t + 8) & ~1] = name + " " + string(u(t))
        il = u(ro + 28)
        if il:
            for t in range(il + 8, il + 8 + u(il + 4) * 20, 20):
                ivars[u(t)] = name + " " + string(u(t + 4))


def fn(a):
    return starts[bisect.bisect_right(starts, a) - 1]


def show(a, end=0):
    end = end or starts[bisect.bisect_right(starts, a)]
    for x, size, m, o in md.disasm_lite(d[a:end], a):
        print(f"{x:x} {m:7} {o}", methods.get(x, ""))


def refs(lo=0x8600, hi=0x68A9C):
    for start, end in pairwise(starts):
        if end <= lo or start >= hi:
            continue
        vals = {}
        for x, sz, m, o in md.disasm_lite(d[start:end], start):
            if m in ("movw", "movt"):
                reg, _, value = o.partition(", #")
                if value:
                    n = int(value, 0)
                    vals[reg] = (
                        n if m == "movw" else (vals.get(reg, 0) & 65535) + (n << 16)
                    )
            if m == "add" and o.endswith(", pc"):
                v = vals.pop(o.split(",")[0], None)
                if v is not None:
                    yield start, x, (x + 4 + v) & 0xFFFFFFFF
            if m in ("bl", "blx", "b.w") and o.startswith("#"):
                yield start, x, int(o[1:], 0)


stubs = {}
for i in range(193):
    idx = struct.unpack_from("<I", b, 0x8ED2C + 4 * i)[0]
    pos = 0x8F4C0 + struct.unpack_from("<I", b, 0x8DF58 + idx * 12)[0]
    stubs[0x77CFC + 4 * i] = b[pos : b.index(b"\0", pos)].decode()
ranges = {}
for i in range(0x8D790, 0x8DF58, 8):
    a, n, k = struct.unpack_from("<IHH", b, i)
    ranges[a + 0x4000] = n, k


def wanted(f):
    return (
        0x85FC <= f < 0xBAB0 or 0x15C50 <= f < 0x16664 or 0x1BB40 <= f < 0x5061C
    ) and f not in methods


def code(lo, hi):
    for addr, (n, k) in sorted(ranges.items()):
        if lo <= addr < hi:
            yield from md.disasm_lite(d[lo:addr], lo)
            lo = addr + (n + 1) // 2 * 2
    yield from md.disasm_lite(d[lo:hi], lo)


def listing():
    for f, g in pairwise(starts):
        if wanted(f):
            yield from code(f, g)


# Jump tables and literal pools in the statically linked model renderer.
ranges.update(
    {
        0x48734: (16, 3),
        0x49136: (16, 3),
        0x4A672: (4, 2),
        0x4A676: (2, 1),
        0x4E0B4: (6, 2),
    }
)
for f, g in pairwise(starts):
    if not 0x48404 <= f < 0x5061C:
        continue
    for x, _, m, o in list(code(f, g)):
        if m.startswith("ldr") and "[pc, #" in o:
            p = (x + 4 & ~3) + int(o.split("#")[1].split("]")[0], 0)
            if f <= p < g:
                ranges[p] = (4, 1)
