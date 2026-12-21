"""Static translation for Gold Knights I and II (ARMv7 Thumb-2)."""

PC_BIAS = 4

import pathlib
import re

from ipas import selected

first = second = None
if 1 in selected():
    import inspect_first108 as first
if 2 in selected():
    import inspect_game as second

# Native service IDs handled by the Windows renderer and engine. The first
# game maps its imports by name and never needs the other game's binary.
HOST_IDS = {
    "_UIImagePNGRepresentation": 0xB2C50,
    "_NSLog": 0xB2C60,
    "_glAlphaFuncx": 0xB2CF0,
    "_glBindTexture": 0xB2CFC,
    "_glBlendEquationOES": 0xB2D00,
    "_glBlendFunc": 0xB2D04,
    "_glClear": 0xB2D0C,
    "_glClearColor": 0xB2D10,
    "_glClearDepthx": 0xB2D14,
    "_glColorPointer": 0xB2D18,
    "_glCompressedTexImage2D": 0xB2D1C,
    "_glCullFace": 0xB2D20,
    "_glDeleteTextures": 0xB2D2C,
    "_glDepthFunc": 0xB2D30,
    "_glDepthMask": 0xB2D34,
    "_glDisable": 0xB2D38,
    "_glDisableClientState": 0xB2D3C,
    "_glDrawArrays": 0xB2D40,
    "_glEnable": 0xB2D44,
    "_glEnableClientState": 0xB2D48,
    "_glFinish": 0xB2D4C,
    "_glFrustumx": 0xB2D54,
    "_glGenTextures": 0xB2D60,
    "_glGetError": 0xB2D64,
    "_glGetString": 0xB2D6C,
    "_glLoadIdentity": 0xB2D70,
    "_glMatrixMode": 0xB2D74,
    "_glOrthox": 0xB2D78,
    "_glScalex": 0xB2D80,
    "_glScissor": 0xB2D84,
    "_glShadeModel": 0xB2D88,
    "_glTexCoordPointer": 0xB2D8C,
    "_glTexEnvx": 0xB2D90,
    "_glTexImage2D": 0xB2D94,
    "_glTexParameterx": 0xB2D98,
    "_glTranslatex": 0xB2D9C,
    "_glVertexPointer": 0xB2DA0,
    "_glViewport": 0xB2DA4,
    "_objc_msgSend": 0xB2E74,
    "_objc_msgSend_stret": 0xB2E7C,
    "_cosf": 0xB2EC4,
    "_free": 0xB2F10,
    "_malloc": 0xB2F1C,
    "_memcpy": 0xB2F24,
    "_memmove": 0xB2F28,
    "_memset": 0xB2F2C,
    "_memset_pattern16": 0xB2F30,
    "_sinf": 0xB2F3C,
    "_sprintf": 0xB2F40,
    "__Unwind_SjLj_Register": 0xB2F64,
    "__Unwind_SjLj_Unregister": 0xB2F6C,
    "___divdi3": 0xB2F70,
    "___divsi3": 0xB2F74,
    "___modsi3": 0xB2F80,
    "___udivsi3": 0xB2F84,
    "_CFAbsoluteTimeGetCurrent": 0xB2F88,
}

out = pathlib.Path("build")
out.mkdir(exist_ok=True)


def data_image(module, end, text_end, output):
    image = bytearray(module.d[:end])
    image[:text_end] = bytes(text_end)
    for a, (size, _) in module.ranges.items():
        image[a : a + size] = module.d[a : a + size]
    for a, _, m, o in module.listing():
        if "[pc" in o and "ldr" in m:
            p = (a + 4 & ~3) + (
                int(o.split("#")[1].split("]")[0], 0) if "#" in o else 0
            )
            image[p : p + 8] = module.d[p : p + 8]
    (out / output).write_bytes(image)


cond = dict(
    eq="Z",
    ne="!Z",
    lo="!C",
    hs="C",
    hi="C&&!Z",
    ls="!C||Z",
    lt="N!=V",
    ge="N==V",
    le="Z||N!=V",
    gt="!Z&&N==V",
    mi="N",
    pl="!N",
    vs="V",
    vc="!V",
)
regs = {f"r{i}": f"r[{i}]" for i in range(16)}
regs.update(
    sb="r[9]", sl="r[10]", fp="r[11]", ip="r[12]", sp="r[13]", lr="r[14]", pc="r[15]"
)


def val(t):
    if t.startswith("#"):
        return hex(int(t[1:], 0) & 0xFFFFFFFF) + "u"
    if t == "pc":
        return hex(pc + PC_BIAS) + "u"
    if t.startswith("-"):
        return "-" + val(t[1:])
    return regs[t]


def shift(x, t):
    m, y = t.split()
    return f"{m}({x},{val(y)})"


def jump(a):
    if a in labels:
        return f"goto L{a:x};"
    if a not in starts and a not in stubs:
        missing.add((pc, a))
    return f"call({a:#x});return;"


def vector(m, typ, o):
    if m in ("vpush", "vpop", "vld1", "vst1"):
        nums = list(map(int, re.findall(r"d(\d+)", o)))
        size = len(nums) * 8
        p = val(re.search(r"\[(\w+)", o)[1]) if "[" in o else "r[13]"
        x = f"v+{nums[0] * 2}"
        y = f"spanAt({p},{size})"
        if m in ("vpush", "vst1"):
            x, y = y, x
        return (
            (f"{p}-={size};" if m == "vpush" else "")
            + f"memcpy({x},{y},{size});"
            + (f"{p}+={size};" if m == "vpop" or "!" in o else "")
        )
    if m == "vmrs":
        return ""

    ts = o.split(", ")

    def item(t, kind="", i=0):
        if t in regs:
            return val(t)
        if t[0] == "#":
            return t[1:]
        j = int(t[1:]) * dict(d=2, q=4, s=1)[t[0]] + i
        return {"f32": f"F({j})", "f64": f"D({j})", "s32": f"((I*)v)[{j}]"}.get(
            kind, f"v[{j}]"
        )

    if m in ("vcmpe", "vcmp"):
        a, b = [item(t, typ) for t in ts]
        return f"N={a}<{b};C=!N;Z={a}=={b};V=false;"
    n = 1 if "64" in typ else dict(d=2, q=4).get(ts[0][0], 1)
    res = ""
    for i in range(n):
        a = item(ts[0], typ.split(".")[0], i)
        b = item(ts[1], typ.split(".")[-1], i)
        if m in ("vmul", "vadd", "vsub", "vorr", "vdiv", "vmla"):
            op = {
                "vdiv": "/",
                "vmla": "*",
                "vmul": "*",
                "vadd": "+",
                "vsub": "-",
                "vorr": "|",
            }[m]
            b += op + item(ts[2], typ, i)
            if m == "vmla":
                b = a + "+" + b
        elif m not in ("vmov", "vcvt"):
            raise ValueError(m)
        res += f"{a}={b};"
    return res


def emit(m, typ, o):
    # Adjust only the renderer's copy of scale. Model transforms read it
    # from object+4, while sprite draws pass it as a stack argument.
    if pc == (0x9978 if module is first else 0x44F0):
        assert m == "ldr" and o == "r0, [r4, #0x20]"
        return "r[0]=impactDrawScale(r[4]-4, M(r[4]+0x20));"
    if pc in ((0x3C678,) if module is first else (0x2DF4E, 0x2DFBA)):
        assert m == "str" and o.endswith(", [sp, #0x28]")
        return f"M(r[13]+0x28)=impactDrawScale(r[4],{val(o.split(',')[0])});"
    if m == "smmla":
        dst, x, y, z = map(val, o.split(", "))
        return f"{dst}={z}+U((L(I({x}))*I({y}))>>32);"
    if m == "vcmpe":
        x, y = o.split(", ")
        a = "F(" + x[1:] + ")"
        b = "0.f" if y == "#0" else "F(" + y[1:] + ")"
        return f"N={a}<{b}; Z={a}=={b}; C=!N; V=({a}!={a} || {b}!={b});"
    if m == "fstmdbx":
        return "r[13]-=12;memcpy(spanAt(r[13],8),v+16,8);"
    if m == "fldmiax":
        return "memcpy(v+16,spanAt(r[13],8),8);r[13]+=12;"
    if m == "add" and o.startswith("pc, pc,"):
        count = (u(pc - 4) & 255) + 1
        return (
            "switch("
            + val(o.split(", ")[2])
            + "){"
            + "".join(f"case {i}: " + jump(pc + 8 + i * 4) for i in range(count))
            + "}"
        )
    if m == "nop":
        return ";"
    if m == "trap":
        return f"fail({pc:#x});"
    if m in ("tbb", "tbh"):
        n, k = ranges[pc + 4]
        z = k - 1
        cases = "".join(
            f"case {j}: " + jump(pc + 4 + 2 * int.from_bytes(d[i : i + z], "little"))
            for j, i in enumerate(range(pc + 4, pc + 4 + n, z))
        )
        return (
            "switch("
            + val(o[5:].split(",")[0].strip("]"))
            + "){"
            + cases
            + f"default:fail({pc:#x});}}"
        )
    if m in ("bl", "blx", "bx"):
        if m == "bx" and o == "lr":
            return "return;"
        return "call(" + val(o) + ");" + ("return;" if m == "bx" else "")
    if m == "b":
        return jump(int(o[1:], 0))
    if m in ("cbz", "cbnz"):
        a, b = o.split(", ")
        return (
            "if("
            + ("!" if m == "cbz" else "")
            + val(a)
            + "){"
            + jump(int(b[1:], 0))
            + "}"
        )
    if m in ("push", "pop", "stm", "ldm", "stmdb", "ldmib", "stmib", "ldmda", "ldmdb"):
        ls = [regs[x] for x in o.split("{")[1][:-1].split(", ")]
        p = regs[o.split(",")[0].strip("!")] if not o.startswith("{") else "r[13]"
        w = "!" in o or o.startswith("{")
        n = len(ls) * 4
        pre = m in ("push", "stmdb", "ldmdb", "ldmda")
        ret = f"{{U ptr={p}" + (f"-{n}" if pre else "") + ";"
        for i, t in enumerate(ls):
            x = f"M(ptr+{(i + int(m in ('ldmib', 'stmib', 'ldmda'))) * 4})"
            ret += f"{t}={x};" if (m == "pop" or m.startswith("ldm")) else f"{x}={t};"
        if w:
            ret += f"{p}=ptr" + ("" if pre else f"+{n}") + ";"
        if "pc" in o:
            ret += "return;"
        return ret + "}"
    if m.startswith(("ldr", "str", "vldr", "vstr")):
        left, right = o.split(", [")
        ts = right.split("]")[0].split(", ")
        base = val(ts[0]) if ts[0] != "pc" else hex(pc + PC_BIAS & ~3) + "u"
        adr = base
        if len(ts) > 1:
            off = val(ts[1])
            adr += "+" + (shift(off, ts[2]) if len(ts) > 2 else off)
        tail = right.split("]")[1]
        ret = "{U ptr=" + adr + ";"
        if tail == "!":
            ret += base + "=ptr;"
        if tail.startswith(", "):
            ret += base + "+=" + val(tail[2:]) + ";"
        if m.startswith("v"):
            size = 8 if left.startswith("d") else 4
            x = "v+" + str(int(left[1:]) * size // 4)
            y = f"spanAt(ptr,{size})"
            if m == "vstr":
                x, y = y, x
            return ret + f"memcpy({x},{y},{size});}}"
        if left == "pc" and m == "ldr":
            return ret + "call(M(ptr));}"
        for i, t in enumerate(left.split(", ")):
            x = val(t)
            y = {"b": "B", "h": "H", "sb": "(int8_t)B", "sh": "(int16_t)H"}.get(
                m[3:], "M"
            ) + f"(ptr+{4 * i})"
            ret += f"{x}={y};" if m.startswith("l") else f"{y}={x};"
        return ret + "}"
    if m.startswith("v"):
        return vector(m, typ, o)
    ts = o.split(", ")
    sh = ts.pop() if " " in ts[-1] else None
    args = list(map(val, ts))
    if sh:
        args[-1] = shift(args[-1], sh)
    dst = args[0]
    if m in ("cmp", "cmn", "tst"):
        return (
            {"cmp": "minus32", "cmn": "plus32", "tst": "nz"}[m]
            + "("
            + ("&" if m == "tst" else ",").join(args)
            + ");"
        )
    flags = m.endswith("s") and m not in ("mls",)
    if flags:
        m = m[:-1]
    x, y = args[-2:]
    if m in ("addw", "subw"):
        m = m[:3]
    if m == "rsb":
        x, y = y, x
        m = "sub"
    if m in ("add", "sub") and flags:
        return "%s=%s(%s,%s);" % (dst, "plus32" if m == "add" else "minus32", x, y)
    op = {
        "add": "+",
        "sub": "-",
        "mul": "*",
        "and": "&",
        "orr": "|",
        "eor": "^",
        "bic": "&~",
    }
    if m in op:
        expr = x + op[m] + y
    elif m in ("lsl", "lsr", "asr"):
        expr = f"{m}({x},{y})"
    elif m in ("mov", "movw"):
        expr = y
    elif m == "mvn":
        expr = "~" + y
    elif m == "movt":
        expr = f"({dst}&65535)|({y}<<16)"
    elif m in ("uxtb", "sxtb", "uxth", "sxth", "sxtah", "uxtah"):
        expr = (
            ("" if len(args) == 2 else x + "+")
            + "("
            + ("u" if m[0] == "u" else "")
            + "int"
            + ("8" if m[-1] == "b" else "16")
            + "_t)"
            + y
        )
    elif m in ("mla", "mls"):
        expr = y + ("+" if m == "mla" else "-") + args[1] + "*" + x
    elif m == "smmul":
        expr = f"(L(I({x}))*I({y}))>>32"
    elif m == "smulbb":
        expr = f"int16_t({x})*int16_t({y})"
    elif m in ("umull", "smull"):
        prod = f"Q({x})*{y}" if m == "umull" else f"L(I({x}))*I({y})"
        return f"wide({dst},{args[1]},{prod});"
    elif m in ("bfc", "bfi"):
        lo, n = [int(t[1:], 0) for t in ts[-2:]]
        mask = ((1 << n) - 1) << lo
        expr = f"({dst}&~{mask}u)" + (
            f"|(({args[1]}<<{lo})&{mask}u)" if m == "bfi" else ""
        )
    else:
        raise ValueError(m)
    return dst + "=" + ("nz(" + expr + ")" if flags else expr) + ";"


def write(path, content):
    path = out / path
    if not path.exists() or path.read_text() != content:
        path.write_text(content)


for module, prefix, unit, dispatcher, index, output, end, text_end in [
    (second, "f", "unit", "native", "dispatch.inc", "game.dat", 0xCFA50, 0x956B0),
    (first, "g", "first", "nativeFirst", "first.inc", "first.dat", 0x98000, 0x68A9C),
]:
    if module is None:
        stub = f"void {dispatcher}(U addr){{ fail(addr); }}\n"
        if dispatcher == "nativeFirst":
            stub += "U firstImport(U addr){ fail(addr); }\n"
        write(index, stub)
        continue
    starts, stubs, d, ranges = module.starts, module.stubs, module.d, module.ranges
    code, wanted = module.code, module.wanted
    data_image(module, end, text_end, output)
    missing = set()
    funcs = []
    for f, g in zip(starts, starts[1:]):
        if not wanted(f):
            continue
        items = list(code(f, g))
        labels = {a for a, *_ in items}
        lines = [f"void {prefix}{f:x}(){{"]
        it = 0
        for pc, s, mn, o in items:
            m, _, typ = mn.partition(".")
            if m.startswith("it"):
                it = len(m) - 1
                lines.append(f"L{pc:x}: ;")
                continue
            test = ""
            if it or (m.startswith("b") and len(m) == 3 and m[1:] in cond):
                test = cond[m[-2:]]
                m = m[:-2]
                it = max(0, it - 1)
            try:
                line = emit(m, typ, o)
            except Exception as e:
                raise RuntimeError(f"{pc:x} {mn} {o}") from e
            if test:
                line = "if(" + test + "){" + line + "}"
            lines.append(f"L{pc:x}: " + (line or ";"))
        funcs.append((f, "\n".join(lines) + "\n}\n"))
    if missing:
        raise RuntimeError(f"Unresolved branch targets {missing}")
    print(len(funcs), "native functions", module.__name__)
    for i in range(12):
        write(
            f"{unit}{i}.cpp",
            '#include "core.h"\n' + "".join(body for _, body in funcs[i::12]),
        )
    table = "".join(f"extern void {prefix}{f:x}();\n" for f, _ in funcs)
    table += f"void {dispatcher}(U addr){{switch(addr){{\n"
    table += "".join(f"case {f:#x}:return {prefix}{f:x}();\n" for f, _ in funcs)
    table += "default:fail(addr);}}\n"
    if module is first:
        shared = HOST_IDS
        table += "U firstImport(U addr){switch(addr){\n"
        for a, name in first.stubs.items():
            if name in shared:
                table += f"case {a:#x}:return {shared[name]:#x}; // {name}\n"
        table += "default:fail(addr);}}\n"
    write(index, table)
