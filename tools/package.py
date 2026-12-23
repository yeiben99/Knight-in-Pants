"""Build the launcher and pack only the files needed to rebuild from two local IPAs."""

import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--albums", type=Path, help="Include both fan albums in the Windows ZIP only")
args = parser.parse_args()
EXE = "KnightInPants.exe"
subprocess.run(
    ["powershell.exe", "-NoProfile", "-File", "launcher/make.ps1"], check=True, cwd=ROOT
)

paths = """
.gitignore .gitattributes LICENSE README.md build.py requirements.txt
launcher/Crest.cs launcher/Cover.cs launcher/Theme.cs
launcher/Tools.cs launcher/compiler.files launcher/compiler.ranges
launcher/Builder.cs launcher/Japan.cs launcher/Launcher.cs launcher/make.ps1 launcher/dependencies.lock
tools/ipas.py tools/inspect_first108.py tools/inspect_game.py tools/translate.py
tools/assets.py tools/compile.py tools/ost.py tools/campaign.py tools/package.py
src/app.rc src/audio.cpp src/controllers.cpp src/controllers.h src/core.h
src/engine.cpp src/first.cpp src/font.cpp src/font.h src/ja_glyphs.h src/game.h src/gl.cpp
src/main.cpp src/menu.cpp src/progress.cpp src/resolution.cpp src/version.txt
tools/ja_font.py tools/japanese.py tools/ja_text.py vendor/BIZUDGothic/OFL.txt vendor/BIZUDGothic/KnightJP.ttf
vendor/minimp3/minimp3.h vendor/minimp3/minimp3_ex.h vendor/minimp3/LICENSE
vendor/SDL3/LICENSE.txt vendor/SDL3/libusb-LICENSE.txt vendor/SDL3/libusb-1.0.30.tar.bz2
vendor/SDL3/bin/libusb-1.0.dll vendor/SDL3/bin/SDL3.dll vendor/SDL3/lib/libSDL3.dll.a
""".split()
paths.extend(
    p.relative_to(ROOT).as_posix()
    for p in (ROOT / "vendor/SDL3/include/SDL3").glob("SDL*.h")
)
assert not any("ja1/" in name or name.lower().endswith(".ipa") for name in paths)
source = {name: (ROOT / name).read_bytes() for name in sorted(paths)}
signature = sha256()
# Only the dependency lock affects native builds in the launcher directory.
for name, data in source.items():
    if name.startswith("launcher/") and name != "launcher/dependencies.lock":
        continue
    if name not in {".gitignore", ".gitattributes", "LICENSE", "README.md", "tools/package.py", "tools/campaign.py"}:
        signature.update(name.encode() + b"\0" + sha256(data).digest())
source["revision.txt"] = (signature.hexdigest() + "\n").encode()
(ROOT / "revision.txt").write_bytes(source["revision.txt"])


def publish(target, files):
    path = ROOT / f"KnightInPants-{target}.zip"
    with ZipFile(path, "w", compression=ZIP_DEFLATED, compresslevel=7) as package:
        for name, data in files.items():
            entry = ZipInfo(name, (2020, 1, 1, 0, 0, 0))
            entry.create_system = 0
            package.writestr(entry, data, compress_type=ZIP_DEFLATED, compresslevel=7)
    with ZipFile(path) as check:
        if check.namelist() != list(files) or any(
            check.read(k) != v for k, v in files.items()
        ):
            raise RuntimeError(f"Bad archive: {path}")
    digest = sha256(path.read_bytes()).hexdigest()
    print(path, len(files), "files", digest)
    if target == "Windows-x64":
        (ROOT / "SHA256SUMS.txt").write_bytes(f"{digest}  {path.name}\n".encode())


publish("Source", source)
bundle = {EXE: (ROOT / EXE).read_bytes(), "README.md": source["README.md"], "LICENSE": source["LICENSE"]}
bundle.update(
    {
        "source/" + name: data
        for name, data in source.items()
        if name not in ("README.md", "LICENSE", ".gitignore", ".gitattributes")
    }
)
if args.albums:
    import ost

    bundle.update(ost.release_tracks(args.albums))
publish("Windows-x64", bundle)
