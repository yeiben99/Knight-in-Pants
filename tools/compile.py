"""Build the statically translated game using a native MinGW-w64 compiler."""

import os
import re
import shutil
import subprocess as sp
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from ipas import selected

toolchain = Path(os.environ.get("MINGW_BIN", r"C:\msys64\ucrt64\bin"))
if toolchain.exists():
    os.environ["PATH"] = str(toolchain) + os.pathsep + os.environ["PATH"]
compiler = shutil.which("g++")
if not compiler or not sp.check_output(
    [compiler, "-dumpmachine"], text=True
).strip().startswith(("x86_64-w64-mingw32", "x86_64-w64-windows-gnu")):
    raise SystemExit("Set MINGW_BIN to a 64-bit MinGW-w64 bin directory.")
out = Path("build")
games = selected()
mask = sum(games)
header = out / "available.h"
version = Path("src/version.txt").read_text(encoding="ascii").strip()
if not re.fullmatch(r"\d+\.\d+\.\d+", version):
    raise SystemExit("Expected major.minor.patch in src/version.txt")
content = (f"#pragma once\nconstexpr int builtGames = {mask};\n"
           f'constexpr char portVersion[] = "v{version}";\n')
if not header.exists() or header.read_text() != content:
    header.write_text(content)
sources = [
    out / f"{prefix}{i}.cpp"
    for prefix in ("first" if n == 1 else "unit" for n in games)
    for i in range(12)
] + sorted(Path("src").glob("*.cpp"))
headers = list(Path("src").glob("*.h")) + [
    Path("vendor/minimp3/minimp3.h"),
    Path("vendor/minimp3/minimp3_ex.h"),
    out / "dispatch.inc",
    out / "first.inc",
    header,
]


def compile_file(src):
    obj = out / (src.stem + ".o")
    if not obj.exists() or any(
        p.stat().st_mtime_ns > obj.stat().st_mtime_ns
        for p in [
            src,
            *(headers if src.parent != out else [Path("src/core.h")]),
            Path(__file__),
        ]
    ):
        sp.run(
            [
                compiler,
                "-std=c++17",
                "-O1",
                "-fno-strict-aliasing",
                "-fwrapv",
                "-Isrc",
                "-Ibuild",
                "-Ivendor/SDL3/include",
                "-c",
                src,
                "-o",
                obj,
            ],
            check=True,
        )
    return obj


for dll in Path("vendor/SDL3/bin").glob("*.dll"):
    shutil.copy2(dll, out / dll.name)
with ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 2)) as pool:
    objects = list(pool.map(compile_file, sources))
sp.run(["windres", "src/app.rc", "-o", out / "icon.o"], check=True)
sp.run(
    [
        compiler,
        "-static",
        "-mwindows",
        out / "icon.o",
        *objects,
        "vendor/SDL3/lib/libSDL3.dll.a",
        "-o",
        out / "GoldKnights.exe",
        "-lgdi32",
        "-lopengl32",
        "-lwinmm",
    ],
    check=True,
)
