"""Build one or both Windows engines from local 1.00.08 / 1.00.04 iOS applications."""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

root = Path(__file__).resolve().parent
os.chdir(root)
sys.path.insert(0, str(root / "tools"))
from ipas import selected

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--out", type=Path, default=root / "PC")
parser.add_argument("--stage", action="store_true", help="Move temporary build outputs into a fresh staging directory")
parser.add_argument("--japanese", type=Path, help="Optional original Japanese artwork for Gold Knights I USA")
parser.add_argument(
    "--music", action="store_true", help="Also prepare the two optional local albums"
)
args = parser.parse_args()
pc = args.out.resolve()
print("[1/5] Checking applications", flush=True)
games = selected()
if args.japanese:
    if 1 not in games:
        parser.error("--japanese requires Gold Knights I USA")
    import japanese
    japanese.original_images(args.japanese)
for i, script in enumerate(("translate", "assets", "compile"), 2):
    print(f"[{i}/5] {script}", flush=True)
    subprocess.run(
        [
            sys.executable,
            "-B",
            "-X",
            "utf8",
            "-c",
            "import sys,runpy;sys.path.insert(0,'tools');sys.argv=sys.argv[1:];runpy.run_path(sys.argv[0],run_name='__main__')",
            f"tools/{script}.py",
        ],
        check=True,
    )
print("[5/5] Testing installed games", flush=True)
subprocess.run(
    [root / "build" / "GoldKnights.exe", "--test", "-41"], check=True, timeout=60
)
for game in games:
    subprocess.run(
        [root / "build" / "GoldKnights.exe", "--test", "95", "0", "0", str(game)],
        check=True,
        timeout=60,
    )
if 2 in games:
    subprocess.run(
        [root / "build" / "GoldKnights.exe", "--test", "-47", "0", "0", "2"],
        check=True, timeout=60,
    )
pc.mkdir(parents=True, exist_ok=not args.stage)
transfer = shutil.move if args.stage else shutil.copy2
for name in ("SDL3.dll", "libusb-1.0.dll", "GoldKnights.exe"):
    transfer(root / "build" / name, pc / name)
for n in games:
    name, data = ("data1", "first.dat") if n == 1 else ("data", "game.dat")
    transfer(root / "build" / data, pc / data)
    if args.stage:
        shutil.move(root / "build" / name, pc / name)
    else:
        shutil.copytree(root / "build" / name, pc / name, dirs_exist_ok=True)
for name in ("LICENSE.txt", "libusb-LICENSE.txt", "libusb-1.0.30.tar.bz2"):
    shutil.copy2(
        root / "vendor" / "SDL3" / name,
        pc / ("SDL3-LICENSE.txt" if name == "LICENSE.txt" else name),
    )
if args.japanese:
    japanese.install(args.japanese, pc)
bundled = Path(os.environ.get("KIP_ALBUMS", root / "music"))
if bundled.is_dir():
    import ost

    for album in ost.ALBUMS:
        for stem in ost.FIRST + ost.SECOND:
            track = bundled / album / (stem + ".mp3")
            if track.is_file():
                (pc / album).mkdir(exist_ok=True)
                shutil.copyfile(track, pc / album / track.name)
if args.music:
    import ost

    for album in ost.ALBUMS:
        ost.prepare(album)
        ost.install(pc, album)
print(pc / "GoldKnights.exe")
