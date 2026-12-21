"""Decode the alternate soundtracks once, keeping the complete stereo tracks."""

import shutil
import subprocess
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "Musica"
ALBUMS = ("remastered", "bigband")
FIRST = ["Loop_makai_03b_16bit_44k"] + [
    f"makai_{number}_16bit_44k"
    for number in "01 02 03a 04i 05 06f 07 08 09b 10 11 12 13".split()
]
SECOND = [f"makai2_{name}" for name in "open3b demo3d m04 m05 m06 m07 m09 m10".split()]


def source_track(root, album, stem):
    if album == "bigband":
        folder = root / "Big band"
    elif stem in FIRST:
        folder = root / "Gold Knights I" / "Remastered"
    else:
        folder = root / "Gold Knights II" / "remastered"
    return folder / (stem + ".mp3")


def release_tracks(root):
    for album in ALBUMS:
        for stem in FIRST + SECOND:
            data = source_track(root, album, stem).read_bytes()
            # Keep the encoded audio and its gapless header, omit ID3 tags and artwork.
            if data.startswith(b"ID3"):
                length = 0
                for byte in data[6:10]:
                    length = (length << 7) | byte
                data = data[10 + length:]
            if data[-128:-125] == b"TAG":
                data = data[:-128]
            if len(data) < 4 or data[0] != 255 or data[1] & 0xFE != 0xFA:
                raise ValueError(f"Expected MPEG-1 Layer III audio for {album}/{stem}")
            # The stereo masters have a complete Xing/Info table. Blank the
            # encoder field with spaces so the decoder still reads gapless timing.
            if data[36:40] not in (b"Xing", b"Info") or data[40:44] != b"\0\0\0\x0f":
                raise ValueError(f"Unexpected MP3 seek table for {album}/{stem}")
            data = data[:156] + b" " * 9 + bytes(12) + data[177:180] + bytes(12) + data[192:]
            yield f"music/{album}/{stem}.mp3", data


def prepare(album):
    output = ROOT / "build" / album
    output.mkdir(parents=True, exist_ok=True)
    for stem in FIRST + SECOND:
        path = source_track(SOURCES, album, stem)
        pcm = subprocess.check_output(
            [
                "ffmpeg",
                "-v",
                "error",
                "-xerror",
                "-i",
                path,
                "-map",
                "0:a:0",
                "-ac",
                "2",
                "-ar",
                "48000",
                "-f",
                "s16le",
                "pipe:1",
            ]
        )
        if not pcm or len(pcm) % 4 or len(pcm) > 32 * 1024 * 1024:
            raise ValueError(f"Invalid track size for {path}")
        with wave.open(str(output / (stem + ".wav")), "wb") as w:
            w.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
            w.writeframes(pcm)
        print(album, stem, len(pcm) // 4, "frames")


def install(pc, album):
    dest = pc / album
    dest.mkdir(parents=True, exist_ok=True)
    for stem in FIRST + SECOND:
        shutil.copy2(ROOT / "build" / album / (stem + ".wav"), dest)


if __name__ == "__main__":
    for album in ALBUMS:
        prepare(album)
        install(ROOT / "PC", album)
