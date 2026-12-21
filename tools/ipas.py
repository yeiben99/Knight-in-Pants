"""Locate the two user-provided applications by bundle identity, not filenames."""

import hashlib
import os
import plistlib
from functools import lru_cache
from pathlib import Path
from zipfile import BadZipFile, ZipFile

ROOT = Path(__file__).resolve().parents[1]
APPS = {
    1: (
        "jp.co.capcom.makaikus",
        "1.00.08",
        "b7eca479b2192fc0e6d81a7bfce9681706bf6b7620a97bba8757613a78effcab",
    ),
    2: (
        "jp.co.capcom.makaik2us",
        "1.00.04",
        "46ac40e55437c08819bb4e05077b3710df1c02e1f0597429179c7b05d5430742",
    ),
}


RESOURCES = {
    1: "a800411c751186968d33c25ee2bf064cc8b794b618bdab63d2a0dfc6e425d2fb",
    2: "03bcad031d623cfd1f599224f4d673d65b4a52cf4536779f7f63f1875bcf8a78",
}


def verify_resources(z, base, number):
    # Check the resource names and payloads, independent of ZIP order or signatures.
    h = hashlib.sha256()
    for name in sorted(z.namelist()):
        if not name.startswith(base):
            continue
        rel = name[len(base) :]
        if "/" in rel or Path(rel).suffix.lower() not in {
            ".txt",
            ".png",
            ".gif",
            ".bmp",
            ".wav",
            ".caf",
            ".mtra",
            ".mbac",
        }:
            continue
        if z.getinfo(name).file_size > 2000000:
            raise ValueError(f"Oversized resource: {rel}")
        h.update(rel.encode("utf-8") + bytes(1) + hashlib.sha256(z.read(name)).digest())
    if h.hexdigest() != RESOURCES[number]:
        raise ValueError(f"Different or incomplete resources for game {number}")


def identify(path):
    with ZipFile(path) as z:
        names = [
            n
            for n in z.namelist()
            if n.startswith("Payload/")
            and n.endswith(".app/Info.plist")
            and n.count("/") == 2
        ]
        if len(names) != 1 or z.getinfo(names[0]).file_size > 1048576:
            raise ValueError("Invalid app bundle")
        info = plistlib.loads(z.read(names[0]))
        identifier = info["CFBundleIdentifier"]
        version = info["CFBundleVersion"]
        base = names[0][:-10]
        for number, (app, required, digest) in APPS.items():
            if identifier != app:
                continue
            if version != required:
                raise ValueError(f"{app} {version}, expected {required}")
            member = base + info["CFBundleExecutable"]
            if (
                z.getinfo(member).file_size > 2_000_000
                or hashlib.sha256(z.read(member)).hexdigest() != digest
            ):
                raise ValueError(f"Unsupported executable in {app} {version}")
            verify_resources(z, base, number)
            return number, base, member
        if identifier == "jp.co.capcom.makaik1fjp":
            raise ReferenceOnly("Japanese artwork is optional. Use --japanese alongside game I USA.")
        raise ValueError(f"Unknown bundle {identifier}")


class ReferenceOnly(ValueError):
    pass


@lru_cache(None)
def selected():
    supplied = {n: os.getenv(f"GK_IPA{n}") for n in APPS}
    paths = [(n, Path(v)) for n, v in supplied.items() if v]
    if not paths:
        paths = [(None, p) for p in sorted(ROOT.glob("*.ipa"))]
    result = {}
    for expected, path in paths:
        try:
            number, base, member = identify(path)
        except ReferenceOnly as exc:
            if expected is not None:
                raise SystemExit(f"{path.name}: {exc}")
            continue
        except (ValueError, KeyError, BadZipFile, OSError, RuntimeError) as exc:
            raise SystemExit(f"{path.name}: {exc}")
        if expected and number != expected:
            raise SystemExit(f"Wrong IPA for game {expected}")
        if number in result:
            raise SystemExit(f"Duplicate IPA for game {number}")
        result[number] = path, base, member
    if not result:
        raise SystemExit("Select at least one supported IPA.")
    return result


def package(number):
    if number not in selected():
        raise SystemExit(f"No IPA for game {number}")
    return selected()[number]


def executable(number):
    path, _, member = package(number)
    with ZipFile(path) as z:
        return z.read(member)


if __name__ == "__main__":
    for game in selected():
        print(game, package(game)[0].name, APPS[game][:2])
