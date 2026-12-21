"""Typeset the PC translation, or install validated optional artwork for I."""
import hashlib
import os
import plistlib
import struct
import tempfile
from functools import lru_cache
from pathlib import Path
from zipfile import ZipFile

from PIL import Image, ImageDraw, ImageFont

import ja_text as ja

ROOT = Path(__file__).resolve().parents[1]
FONT = ROOT / "vendor/BIZUDGothic/KnightJP.ttf"
TIPS = [f"helpmsg{g}_{i}" for g in range(7) for i in range(3 if g else 10)]
UPGRADES = [f"custom_txt_{i:02}" for i in range(6)]
NAMES = sorted(["title", "op-txt", "ed-txt", "msg_box", *TIPS, *UPGRADES])
JP_EXECUTABLE = "e69377ac1bf2b0ed59a877d79b25c8695ca8d322f5a7d52c4b440c9fb9870cd5"
JP_IMAGES = "f776db86dc2228077558fb2596b32465231dc5a2de881c59121c083aa43b7729"


def texture(out, name, image):
    (out / f"{name}_ja.rgba").write_bytes(struct.pack("<II", *image.size) + image.tobytes())


@lru_cache(None)
def font(px):
    return ImageFont.truetype(str(FONT), px, layout_engine=ImageFont.Layout.BASIC)


def line(canvas, value, y, px, color="#ffffff", stroke=1, edge="#030715"):
    draw = ImageDraw.Draw(canvas)
    while True:
        face = font(px)
        l, t, r, b = draw.textbbox((0, 0), value, font=face, stroke_width=stroke)
        if r-l <= canvas.width-12:
            break
        px -= 1
    x = (canvas.width - l - r) // 2
    top = y - (t+b)//2
    if top+t < 0 or top+b > canvas.height:
        raise ValueError(f"Clipped Japanese line: {value}")
    draw.text((x, top), value, font=face, fill=color, stroke_width=stroke, stroke_fill=edge)


def typeset(out):
    # The same texture names and logical dimensions are used in both paths.
    for name, value in zip(TIPS, ja.TIPS, strict=True):
        canvas = Image.new("RGBA", (480, 62), "black")
        lines = value.splitlines()
        for i, text in enumerate(lines):
            line(canvas, text, 31+(2*i+1-len(lines))*12, 18)
        texture(out, name, canvas)
    for name, value in zip(UPGRADES, ja.UPGRADES, strict=True):
        canvas = Image.new("RGBA", (480, 72))
        lines = value.splitlines()
        for i, text in enumerate(lines):
            line(canvas, text, 24+(2*i+1-len(lines))*11, 17)
        line(canvas, ja.WARNING, 59, 15, "#ff847c")
        texture(out, name, canvas)
    for name, size, paragraphs in [("op-txt", (290, 776), ja.PROLOGUE),
                                   ("ed-txt", (272, 838), ja.EPILOGUE)]:
        canvas = Image.new("RGBA", size)
        for start, paragraph in paragraphs:
            for i, text in enumerate(paragraph.splitlines()):
                line(canvas, text, start+11+i*28, 19, "#fff2ce", 2)
        texture(out, name, canvas)
    canvas = Image.new("RGBA", (384, 172))
    line(canvas, ja.QUESTION, 32, 18, stroke=2)
    texture(out, "msg_box", canvas)
    canvas = Image.new("RGBA", (332, 185))
    for value, y, px, color, accent in [(ja.TITLE[0], 58, 98, "#ffcc58", "#ac2320"),
                                         (ja.TITLE[1], 146, 55, "#f7fbff", "#224c9a")]:
        line(canvas, value, y+3, px, accent, 6, "#080c1a")
        line(canvas, value, y, px, color, 3, accent)
    texture(out, "title", canvas)


def original_images(path):
    with ZipFile(path) as z:
        members = [n for n in z.namelist() if n.startswith("Payload/") and
                   n.endswith(".app/Info.plist") and n.count("/") == 2]
        if len(members) != 1 or z.getinfo(members[0]).file_size > 1048576:
            raise ValueError("Invalid app bundle")
        info = plistlib.loads(z.read(members[0]))
        if (info["CFBundleIdentifier"], info["CFBundleVersion"]) != ("jp.co.capcom.makaik1fjp", "1.00.00"):
            raise ValueError("Expected Gold Knights I Japan 1.00.00")
        base = members[0][:-len("Info.plist")]
        member = base + info["CFBundleExecutable"]
        if z.getinfo(member).file_size != 1799856 or hashlib.sha256(z.read(member)).hexdigest() != JP_EXECUTABLE:
            raise ValueError("Unsupported Japanese executable")
        images = {}
        for name in NAMES:
            entry = base + name + ".png"
            if z.getinfo(entry).file_size > 65536 or z.namelist().count(entry) != 1:
                raise ValueError("Invalid Japanese artwork: " + name)
            images[name] = z.read(entry)
        if hashlib.sha256(b"".join(images.values())).hexdigest() != JP_IMAGES:
            raise ValueError("Incomplete or modified Japanese artwork")
        return images


def install(path, pc):
    # Import resources only. Never copy or run the Japanese executable.
    from assets import decode_png
    out = Path(pc) / "data1"
    if not (Path(pc) / "first.dat").is_file() or not (out / "title_ja.rgba").is_file():
        raise ValueError("Gold Knights I USA must be installed first")
    images = original_images(path)
    dest = out / "jp-original"
    with tempfile.TemporaryDirectory(dir=out, prefix="jp-") as tmp:
        staged = Path(tmp) / "art"
        staged.mkdir()
        for name, data in images.items():
            texture(staged, name, decode_png(data))
        (staged / "enabled").write_text("1.00.00\n", encoding="ascii")
        old = Path(tmp) / "old"
        if dest.exists():
            dest.rename(old)
        try:
            staged.rename(dest)
        except OSError:
            if old.exists():
                old.rename(dest)
            raise


if __name__ == "__main__":
    install(os.environ["GK_IPA_JP"], os.environ["KIP_PC"])

