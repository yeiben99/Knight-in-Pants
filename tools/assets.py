"""Prepare local Gold Knights II resources for Windows, without modifying the IPA."""

import argparse
import struct
import wave
import zlib
from collections import Counter
from io import BytesIO
from pathlib import Path
from zipfile import ZipFile

from ipas import selected, verify_resources
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
BUNDLE = "Payload/makaik2en.app/"
COPY = {".bmp", ".wav", ".mbac", ".mtra", ".txt"}


def decode_png(data):
    if data[12:16] != b"CgBI":
        return Image.open(BytesIO(data)).convert("RGBA")

    # Apple stores premultiplied BGRA, with raw DEFLATE across IDAT chunks.
    # Rewrap the filtered scanlines for Pillow's standard PNG filter decoder.
    pos = 8
    compressed = bytearray()
    while pos < len(data):
        size, tag = struct.unpack_from(">I4s", data, pos)
        if tag == b"IHDR":
            header = data[pos : pos + 12 + size]
            if header[16:21] != bytes([8, 6, 0, 0, 0]):
                raise ValueError("Unsupported CgBI format")
        if tag == b"IDAT":
            compressed.extend(data[pos + 8 : pos + 8 + size])
        pos += 12 + size
    stream = zlib.compress(zlib.decompress(compressed, -15), 1)
    crc = zlib.crc32(b"IDAT" + stream)
    chunk = struct.pack(">I", len(stream)) + b"IDAT" + stream + struct.pack(">I", crc)
    im = Image.open(BytesIO(data[:8] + header + chunk + data[-12:]))
    return Image.frombytes("RGBa", im.size, im.tobytes(), "raw", "BGRa").convert("RGBA")


# Apple IMA4 uses 34-byte mono packets, high 9 bits of the predictor and a
# 7-bit step index. The first nibble is stored in the low half of each byte.
STEPS = (
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,
    66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,
    371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,
    1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,
    6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,
    20350,22385,24623,27086,29794,32767
)


def ima_step(index, code):
    step = STEPS[index]
    delta = (step >> 3) + sum(step >> shift for shift in range(3) if code & (4 >> shift))
    index += (-1, -1, -1, -1, 2, 4, 6, 8)[code & 7]
    return min(88, max(0, index)), -delta if code & 8 else delta


def ima_byte(index, value):
    mid, first = ima_step(index, value & 15)
    end, second = ima_step(mid, value >> 4)
    return end, first, second


IMA = [[ima_byte(i, b) for b in range(256)] for i in range(89)]


def decode_ima4(packets):
    from array import array
    pcm = array("h")
    append = pcm.append
    sample = index = 0
    for header, block in struct.iter_unpack(">h32s", packets):
        predictor, step = header & ~127, header & 127
        if step >= len(STEPS):
            raise ValueError("Invalid IMA4 step index")
        # Carry the low predictor bits across contiguous packets.
        if index != step or abs(sample - predictor) > 127:
            index, sample = step, predictor
        for b in block:
            index, d1, d2 = IMA[index][b]
            sample += d1
            if sample < -32768: sample = -32768
            elif sample > 32767: sample = 32767
            append(sample)
            sample += d2
            if sample < -32768: sample = -32768
            elif sample > 32767: sample = 32767
            append(sample)
    return pcm.tobytes()



def convert_music(data, dest):
    # The game's pakt reports zero packets, although it gives correct frame
    # counts. The first four data bytes are the edit count, not audio.
    chunks = {}
    pos = 8
    while pos < len(data):
        tag, size = struct.unpack_from(">4sQ", data, pos)
        chunks[tag] = data[pos : pos + 12 + size]
        pos += 12 + size
    desc = struct.unpack_from(">d4s5I", chunks[b"desc"], 12)
    if desc != (22050, b"ima4", 0, 34, 64, 1, 0):
        raise ValueError(f"{dest.name}: unsupported CAF format")
    _, frames, priming, padding = struct.unpack_from(">2Q2I", chunks[b"pakt"], 12)
    pcm = decode_ima4(chunks[b"data"][16:])
    if len(pcm) != 2 * (frames + priming + padding):
        raise ValueError(f"{dest.name}: unexpected decoded length")
    with wave.open(str(dest), "wb") as w:
        w.setparams((1, 2, 22050, frames, "NONE", "not compressed"))
        w.writeframes(pcm[2 * priming : 2 * (priming + frames)])


def japanese_art(out):
    from japanese import typeset

    typeset(out)


def prepare(ipa, out, bundle, game):
    counts = Counter()
    with ZipFile(ipa) as z:
        verify_resources(z, bundle, game)
        if bundle + "title.png" not in z.namelist():
            raise SystemExit("Missing title image.")
        out.mkdir(parents=True, exist_ok=True)
        # Keep the cover available if the player moves the IPA after setup.
        backdrop = "interface.bmp" if game == 1 else "worldmap.png"
        with ZipFile(out / "launcher.zip", "w") as cover:
            for name in ("title.png", "player1.png", "player2.png", backdrop):
                cover.writestr(name, z.read(bundle + name))
        for info in z.infolist():
            if not info.filename.startswith(bundle):
                continue
            name = info.filename[len(bundle) :]
            if not name or Path(name).name != name or name.lower().startswith("jquery"):
                continue
            target = out / name
            ext = target.suffix.lower()
            if name == "SE13.wav" and game == 1:
                # Rewrite PCM with a conventional header (this WAV also has a fact chunk).
                with (
                    wave.open(BytesIO(z.read(info))) as src,
                    wave.open(str(target), "wb") as w,
                ):
                    w.setparams(src.getparams())
                    w.writeframes(src.readframes(src.getnframes()))
            elif ext in COPY:
                target.write_bytes(z.read(info))
            elif ext == ".png":
                im = decode_png(z.read(info))
                target.with_suffix(".rgba").write_bytes(
                    struct.pack("<II", *im.size) + im.tobytes()
                )
                if name == "Icon-60@2x.png":
                    im.save(
                        out.parent / "app.ico",
                        sizes=[(i, i) for i in (16, 24, 32, 48, 64, 96, 120)],
                    )
            elif ext == ".caf":
                convert_music(z.read(info), target.with_suffix(".wav"))
            else:
                continue
            counts[ext] += 1
    if game == 1:
        japanese_art(out)
    if game == 2:
        # II ships the common splash in BMP format only.
        im = Image.open(out / "caplogo240-cbrs.bmp").convert("RGBA")
        (out / "caplogo240-cbrs.rgba").write_bytes(
            struct.pack("<II", *im.size) + im.tobytes()
        )
    print(
        f"{out}: "
        + ", ".join(f"{n} {k}" for k, n in sorted(counts.items()))
        + (", app.ico" if game == 2 else "")
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    from ipas import package

    parser.add_argument("--out", type=Path, default=ROOT / "build" / "data")
    args = parser.parse_args()
    for game in selected():
        path, base, _ = package(game)
        prepare(path, args.out if game == 2 else args.out.parent / "data1", base, game)
