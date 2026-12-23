"""Verify the mobile campaign paths and PC menus using isolated progress."""

import os
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[1]
exe = (
    root / (sys.argv[1] if len(sys.argv) > 1 else "PC") / "GoldKnights.exe"
).resolve()
screens = root / "build/tests/campaign"
screens.mkdir(parents=True, exist_ok=True)
checked = 0


def run(name, *args, patterns=(), cwd=None):
    global checked
    ppm = exe.with_name("screen.ppm")
    ppm.unlink(missing_ok=True)
    proc = subprocess.run(
        [exe, "--test", *map(str, args)], cwd=cwd, timeout=40, capture_output=True
    )
    log = proc.stderr.decode(errors="replace").replace("\r\n", "\n")
    (screens / (name + ".log")).write_text(log, encoding="utf-8")
    if proc.returncode or "FAIL" in log or "missing " in log:
        raise RuntimeError((name, proc.returncode, log[-500:]))
    for pattern in patterns:
        assert re.search(pattern, log), (name, pattern, log[-400:])
    with Image.open(ppm) as frame:
        expected = tuple(args[4:6]) if args[0] == -42 else (960, 540)
        if args[0] == -60 and args[4] == 4:
            expected = (1920, 1080)
        assert frame.size == expected
        if args[0] == -31 or "credits" in name or "card" in name:
            assert frame.getbbox(), name
        frame.save(screens / (name + ".png"))
    ppm.unlink()
    checked += 1
    print(name, "OK", flush=True)
    return log


# Detect compiled engines, ignoring stale data files in an older installation.
selector = subprocess.run(
    [exe, "--test", "-41"], timeout=45, capture_output=True, check=True
)
mask = int(re.search(rb"installed ([123])", selector.stderr)[1])
games = [n for n in (1, 2) if mask & n]
assert (
    b"ost makai2_open3b" if 2 in games else b"ost makai_01_16bit_44k"
) in selector.stderr
print("Selector and audio OK", games)
for game in games:
    prefix = f"gk{game}-"
    for view in range(5):
        run(prefix + f"bindings-scale-{view}", -60, 0, 0, game, view, game - 1)
    with Image.open(screens / (prefix + "bindings-scale-2.png")) as one, Image.open(
        screens / (prefix + "bindings-scale-4.png")
    ) as three:
        expected = Image.new("RGB", three.size)
        native = one.crop((240, 110, 720, 430))
        assert native.getbbox()
        expected.paste(native.resize((1440, 960), Image.Resampling.NEAREST), (240, 60))
        assert ImageChops.difference(expected, three).getbbox() is None
    for hero in [0, 1]:
        run(
            prefix + f"intro-{hero}",
            -30,
            0,
            hero,
            game,
            0,
            1170,
            patterns=["stage [67] ", "stage 0 state 0 ", "final stage 0 state 2 ",
                      "playback makai_02_16bit_44k loop=0" if game == 1 else "playback makai2_m02 loop=0"],
        )
        run(prefix + f"skip-{hero}", -33, 0, hero, game)
        for touch in (0, 1):
            run(prefix + f"intro-touch-{hero}-{touch}", -30, 0, hero, game, 0, 120, 0, 0, 1, touch)
        with Image.open(screens / (prefix + f"intro-touch-{hero}-0.png")) as a, Image.open(
            screens / (prefix + f"intro-touch-{hero}-1.png")
        ) as b:
            diff = ImageChops.difference(a, b).getbbox()
            assert diff and diff[2] <= 170 and diff[3] <= 80, (game, hero, diff)
        # Start the original clear routine, not a simulated fight with the boss.
        run(
            prefix + f"ending-{hero}",
            -30,
            5,
            hero,
            game,
            3,
            1600,
            patterns=[
                "stage 8 state 10 result 1"
                if game == 1
                else "stage 7 state 14 result 1"
            ],
        )
    run(prefix + "ending-scene", -30, 5, 0, game, 3, 215)
    run(prefix + "credits", -30, 5, 0, game, 3, 850, patterns=["credits [1-9]"])
    for mode in range(1, 5 if game == 1 else 4):
        run(
            prefix + f"extra-ending-{mode}",
            -30,
            5,
            0,
            game,
            3,
            1600,
            mode,
            patterns=[
                "stage 6 state 5 result 1" if game == 1 else "stage 7 state 14 result 1"
            ],
        )
    run(prefix + "victory", -30, 0, 0, game, 1, 100, patterns=["stage 0 state 5 ",
        "playback makai_11_16bit_44k loop=0" if game == 1 else "playback makai2_m11 loop=0"])
    for panel in range(7 if game == 1 else 8):
        run(prefix + f"panel-{panel}", -31, 0, 0, game, panel, 0, panel % 4)
    with TemporaryDirectory() as folder:
        run(
            prefix + "records",
            -32,
            0,
            0,
            game,
            cwd=folder,
            patterns=["replay [0-9]+ ticks"] if game == 2 else [],
        )
        base = Path(folder) / ("test-GoldKnights" + "I" * game)
        assert not base.with_suffix(".sav").exists()
        assert (
            int.from_bytes(Path(str(base) + "-extras.sav").read_bytes(), "little") == 3
        )
        assert (
            int.from_bytes(base.with_suffix(".sav.records").read_bytes()[:4], "little")
            == 12345
        )
        if game == 2:
            run("replays", -31, 0, 0, 2, 7, 0, 1, cwd=folder)
            run("replay-delete", -31, 0, 0, 2, 8, 0, 1, cwd=folder)
            data = base.with_suffix(".sav.replay1").read_bytes()
            assert data[:4] == b"GKR2" and len(data) == 36 + 2 * int.from_bytes(data[24:28], "little")
            sixth = base.with_suffix(".sav.replay6")
            assert sixth.read_bytes() == data
            def check_date(name):
                log = run(name, -48, 0, 0, 2, cwd=folder)
                return re.search(r"replay date (.{19})", log)[1]
            date = check_date("sixth")
            os.utime(sixth, (1000000000, 1000000000))
            assert check_date("sixth-copied") == date
            sixth.write_bytes(b"GKR1" + data[4:28] + data[36:])
            os.utime(sixth, (1000000000, 1000000000))
            assert check_date("sixth-legacy").startswith("2001-09")

if 1 in games:
    for case in range(5):
        run(f"gk1-continue-{case}", -39, 2, 0, 1, case, 0)
if 2 in games:
    for lang in range(3):
        run(f"gk2-map-tip-{lang}", -30, 0, 0, 2, 0, 790, 0, 0, lang, patterns=["map tip 0/0 tick 675"])
        run(f"gk2-map-boss-{lang}", -30, 5, 1, 2, 4, 685, 0, 0, lang,
            patterns=["map tip 6/0 tick 185", "map tip 6/[12] tick 635"])
    run("gk2-upgrades-paused", -34, 0, 0, 2, 8, 0, 1)
    run("gk2-replay-button", -30, 0, 0, 2, 1, 50)
    run(
        "gk2-continue",
        -30,
        5,
        1,
        2,
        4,
        1650,
        patterns=["state 4 .* lives 0", "stage 5 state 0 .* lives 3"],
    )
    run("gk2-stop", -30, 5, 1, 2, 5, 1750, patterns=["state 4 result 1", "playback makai2_m12 loop=0"])
    for mode in [0, 3]:
        run(f"gk2-lancelot-{mode}", -30, 5, 0, 2, 6, 0, mode, 0, 0)
        run(
            f"gk2-card-{mode}",
            -30,
            5,
            0,
            2,
            3,
            1080,
            mode,
            patterns=[f"card {1 if not mode else 3} "],
        )
        run(f"gk2-card-bars-{mode}", -30, 5, 0, 2, 3, 1080, mode, 0, 1, 0, 1)
        with Image.open(screens / f"gk2-card-bars-{mode}.png") as bars, Image.open(
            screens / f"gk2-card-{mode}.png"
        ) as wide:
            assert bars.getbbox() == (75, 0, 885, 540)
            assert wide.getbbox() == (0, 0, 960, 540)
            assert not ImageChops.difference(bars, wide).crop((75, 0, 885, 540)).getbbox()
print(checked, "campaign tests passed")

# The boot prologue precedes character selection and is independent of stage 1.
before_opening = checked
for game in games:
    prefix = f"gk{game}-opening-"
    song = "makai_01_16bit_44k" if game == 1 else "makai2_open3b"

    def opening(name, ticks, skip=-1, lang=0, bars=0, touch=0, patterns=(), after_game=False):
        run(prefix + name, -45, 0, 0, game, ticks, skip, lang, bars, touch, 1, int(after_game),
            patterns=[f"ost {song} ", f"playback {song} loop=0", *patterns])
        if after_game:
            theme = "makai_13_16bit_44k" if game == 1 else "makai2_m13"
            cue = "data1/SE14.wav" if game == 1 else "data/makai02_s14.wav"
            log = (screens / (prefix + name + ".log")).read_text()
            assert f"playback {theme} loop=1" in log and f"menu cue {cue}" in log
        with Image.open(screens / (prefix + name + ".png")) as im:
            assert im.getbbox(), name
            assert bool(im.crop((0, 0, 70, 540)).getbbox()) != bool(bars), name
            return im.copy()

    y = 384 if game == 1 else 360
    scene = opening("scene", 120, patterns=[f"title 0 text 7[0-9]+ y {y} fade 0"])
    touch = opening("touch", 120, touch=1)
    x0, y0, x1, y1 = ImageChops.difference(scene, touch).getbbox()
    assert x0 >= 90 and y0 >= 15 and x1 <= 180 and y1 <= 76
    opening("original", 448, lang=1, bars=1, patterns=["title 0 text 7"])
    # Match elapsed time on the title, not elapsed time since boot. A skipped
    # camera must be at the same point as after the complete localized scroll.
    for lang in range(5):
        end = 601 if game == 1 else 591 if lang in (0, 2) else 588
        bars = lang % 2
        title = opening(f"title-{lang}", end + 50, lang=lang, bars=bars,
                        patterns=[f"transition {end}", "title 1 text 0 .*fade 0"])
        early = opening(f"early-{lang}", 27 + 50, 1, lang, bars,
                        patterns=["transition 27", "title 1 text 0 .*fade 0", "returned to title"])
        assert title.tobytes() == early.tobytes(), (game, lang, "early skip")
        if lang in (0, 1):
            returned = opening(f"return-{lang}", 77, 1, lang, bars,
                               patterns=["returned to title 51"], after_game=True)
            assert title.tobytes() == returned.tobytes(), (game, lang, "return")
        if lang == 0:
            for at in (40, 300, end - 16):
                skipped = opening(f"skip-{at}", at + 14 + 50, at, patterns=[f"transition {at + 14}"])
                assert title.tobytes() == skipped.tobytes(), (game, at)
            later = opening("moving", end + 80)
            assert ImageChops.difference(title, later).crop((0, 0, 960, 310)).getbbox()
            assert later.tobytes() == opening("moving-skip", 27 + 80, 1).tobytes()
    assert ImageChops.difference(scene, opening("english", 120, lang=1)).getbbox()
if mask == 3:
    run("opening-switch", -6, 0, 0, 1)
print(checked - before_opening, "opening tests passed")

if 1 in games:
    before_art = checked
    jp_base = {p.name for p in (exe.parent / "data1").glob("*_ja.rgba")}
    assert len(jp_base) == 38
    jp_extra = exe.parent / "data1" / "jp-original"
    if (jp_extra / "enabled").is_file():
        assert {p.name for p in jp_extra.glob("*_ja.rgba")} == jp_base
        assert (jp_extra / "title_ja.rgba").read_bytes() != (jp_extra.parent / "title_ja.rgba").read_bytes()
    for i, label in enumerate(("on", "selector", "title", "story", "upgrades", "map",
                               "exit", "options", "ending", "second", "off")):
        if label == "second" and 2 not in games:
            continue
        run("gk1-ja-" + label, -49, 0, 0, 1, i, 1, int(label == "options"))
    with Image.open(screens / "gk1-ja-map.png") as im:
        assert im.getpixel((40, 510)) == im.getpixel((80, 510)) == (0, 0, 0)
    for name, args in [("opening", (-45, 0, 0, 1, 448, -1, 1, 1, 0, 1, 0)),
                       ("credits", (-30, 5, 0, 1, 3, 850, 0, 0, 1, 0, 0))]:
        for ja in (0, 1):
            run(f"gk1-ja-{name}-{ja}", *args, ja)
        with Image.open(screens / f"gk1-ja-{name}-0.png") as a, Image.open(
            screens / f"gk1-ja-{name}-1.png"
        ) as b:
            diff = ImageChops.difference(a, b).getbbox()
            assert diff and diff[0] >= 100 and diff[2] <= 860, (name, diff)
    # The Japanese UI must be independent of the shared PC language. Exercise
    # both entry points, including switching back to Italian in Game Options.
    for i, name in enumerate(("select", "menu", "from-game", "italian", "new", "extras", "records", "layout"), 11):
        run("gk1-ja-" + name, -49, 0, 0, 1, i, 4, int(i in (13, 14)))
    def japanese_frame(name):
        with Image.open(screens / f"gk1-ja-{name}.png") as image:
            return image.tobytes()
    assert japanese_frame("options") == japanese_frame("from-game")
    assert japanese_frame("options") != japanese_frame("italian")
    for i, name in [(11, "select"), (12, "menu")]:
        run("gk1-ja-" + name + "-es", -49, 0, 0, 1, i, 0, 0)
        assert japanese_frame(name) == japanese_frame(name + "-es")
    print(checked - before_art, "Japanese artwork and interface tests passed")


# Exercise the dedicated original options button on the title and pause screens,
# then re-read the preferences and compare live and newly created touch controls.
before_options = checked
for game in games:
    for language in range(5):
        run(
            f"gk{game}-options-{language}",
            -34,
            0,
            0,
            game,
            3,
            language,
            language % 4,
            language % 2,
        )
        # All four option labels use the original blue outline, including
        # translations. Exclude the cursor, value column and selected fill.
        with Image.open(screens / f"gk{game}-options-{language}.png") as menu:
            for y in (147, 214, 282, 349):
                r, _, b = menu.crop((184, y - 24, 489, y + 23)).split()
                blue = ImageChops.subtract(b, r).histogram()
                assert sum(blue[145:]) > 80, (game, language, y)
    for device in range(4):
        for preview, panel in [(1, "title"), (4, "pause")]:
            run(
                f"gk{game}-options-{panel}-{device}",
                -34,
                0,
                0,
                game,
                preview,
                0,
                device,
                device % 2,
            )
    run(f"gk{game}-options-default", -34, 0, 0, game, 2, 1, 0)
    run(f"gk{game}-options-resume", -34, 0, 0, game, 0, 0, 1)
    for name, preview in (("pad-layout", 5), ("pad-move", 6), ("options-reload", 7)):
        run(f"gk{game}-{name}", -34, 0, 0, game, preview, 0, 1)
    with Image.open(screens / f"gk{game}-options-resume.png") as live:
        with Image.open(screens / f"gk{game}-options-reload.png") as fresh:
            assert live.tobytes() == fresh.tobytes()
print(checked - before_options, "game options tests passed")

for game in games:
    run(
        f"gk{game}-typography",
        -35,
        0,
        0,
        game,
        patterns=[rf"font language {lang} pages [1-9]" for lang in range(5)],
    )
print(len(games), "typography tests passed")

before_menus = checked
for game in games:
    for lang in range(5 + (game == 1)):
        for bars in (0, 1):
            preview = lang * 2 + bars
            run(f"gk{game}-navigation-{lang}-{bars}", -50, 1, bars, game, preview,
                lang % 5, (lang + bars) % 4, bars, int(lang == 5),
                patterns=["checked 6 pause rows, 29 help pages" if game == 1 else "checked 8 pause rows"])
print(checked - before_menus, "navigation tests passed")

before_pointer = checked
with TemporaryDirectory() as folder:
    for game in games:
        save = Path(folder) / ("test-GoldKnights" + "I" * game + ".sav")
        for hero in (0, 1):
            for bars in (0, 1):
                save.write_bytes((1 if not bars else 4).to_bytes(4, "little"))
                original = save.read_bytes()
                run(f"gk{game}-pointer-{hero}-{bars}", -51, 1, hero, game, bars,
                    2 * hero + bars, (game + hero + bars) % 5,
                    patterns=[r"pointer controls mask (27|31)"], cwd=folder)
                assert save.read_bytes() == original
print(checked - before_pointer, "pointer tests passed")


# Sample the unobstructed canvas while the camera is inside each level.
# A moving gameplay test can already be back on the map by frame 200.
before_background = checked
for game in games:
    palette = [(5, 11, 28), (0, 21, 21), (45, 35, 15), (6, 3, 3), (11, 7, 29), (11, 7, 29)]
    if game == 2:
        palette = [(0, 0, 0)] * 6
    for stage, expected in enumerate(palette):
        name = f"gk{game}-background-{stage + 1}"
        run(name, -9, stage, 0, game, 100)
        with Image.open(screens / (name + ".png")) as im:
            count, color = max(im.getcolors(im.width * im.height))
            assert 20000 < count < im.width * im.height * .8, (name, count)
            assert all(abs(a - b) <= 1 for a, b in zip(color, expected)), (name, color)
    if game == 1:
        for hero, sky in enumerate(((11, 7, 28), (3, 3, 7))):
            name = f"gk1-intro-native-{hero}"
            run(name, -30, 0, hero, game, 0, 120, 0, 0, 1, 0, 1, 0, 4, 1)
            with Image.open(screens / (name + ".png")) as native, Image.open(
                screens / f"gk1-intro-touch-{hero}-0.png"
            ) as wide:
                # Exclude only the black bars around the centered 480 x 320 image.
                assert native.getbbox() == (240, 110, 720, 430)
                for scene in (native.crop(native.getbbox()), wide):
                    count, color = max(scene.getcolors(scene.width * scene.height))
                    assert count > 20000 and all(abs(a - b) <= 1 for a, b in zip(color, sky)), (name, color)
print(checked - before_background, "background tests passed")

before_gameplay = checked
for game in games:
    for hero in [0, 1]:
        for stage in range(6):
            run(
                f"gk{game}-run-{hero}-{stage + 1}",
                200,
                stage,
                hero,
                game,
                patterns=[r"tick [0-9]+ state 2 xy"],
            )
print(checked - before_gameplay, "gameplay tests passed")


# At 720p the bottom of the key prompt used to sample the next glyph row.
# Check for two continuous lines of orange ink, without stray pixels between them.
before_visual = checked
for game in games:
    for width, height in ((960, 540), (1280, 720), (1920, 1080)):
        name = f"gk{game}-key-{height}"
        run(name, -42, 0, 1, game, width, height)
        with Image.open(screens / (name + ".png")) as im:
            pixels = im.load()
            rows = [
                any(
                    r > 150 and g < 120 and b < 50
                    for r, g, b in (pixels[x, y] for x in range(width * 35 // 100, width * 65 // 100))
                )
                for y in range(height * 86 // 320, height * 126 // 320)
            ]
            assert sum(b and not a for a, b in zip([False] + rows, rows)) == 2, name

    def impact(kind, reduced):
        name = f"gk{game}-impact-{kind}-{reduced}"
        run(name, -16, 0, 1, game, kind, reduced)
        with Image.open(screens / (name + ".png")) as im:
            return im.copy()

    empty = impact(-1, 0)
    kinds = (1, 3, 4)
    controls = (0, 2, 5, 6, 12, 16, 20, 21, 22) if game == 1 else (2, 5, 6, 17, 20, 21, 22, 23)
    for kind in (*kinds, *controls):
        original, reduced = impact(kind, 0), impact(kind, 1)
        if kind not in kinds:
            assert original.tobytes() == reduced.tobytes(), (game, kind)
            continue
        areas = []
        for image in (original, reduced):
            diff = ImageChops.difference(image, empty).point(lambda value: 255 if value > 10 else 0)
            bounds = diff.getbbox()
            assert bounds, (game, kind)
            x, y, right, bottom = bounds
            areas.append((right - x) * (bottom - y))
        assert 0 < areas[1] < areas[0] * 0.5, (game, kind, areas)
print(checked - before_visual, "sprite and impact tests passed")

# Enter Upgrades through both real menu routes, including a return to the title
# while the second hero is highlighted. Only one weapon may reach gameplay.
before_upgrades = checked
for game in games:
    for panel in range(6):
        run(f"gk{game}-upgrade-scope-{panel}", -46, 0, 0, game, panel, panel % 5,
            (panel + 1) % 4, panel % 2, patterns=["both weapons configured, second hero active"])
print(checked - before_upgrades, "upgrade menu tests passed")

# Traverse both directions with keyboard and gamepad bindings before starting each mode.
before_modes = checked
for game in games:
    for mode in range(5 if game == 1 else 4):
        for device in range(4):
            run(
                f"gk{game}-mode-{mode}-{device}",
                -43, 0, device % 2, game, mode, (mode + device) % 5, device, device % 2,
            )
print(checked - before_modes, "mode selector tests passed")

# Run the same inputs in fresh processes. Include passive runs to exercise damage.
before_traces = checked
for game in games:
    for stage in range(6):
        for hero in (0, 1):
            for attack in ((0, 1) if stage == 0 else (1,)):
                traces = []
                for fx in (0, 1):
                    name = f"gk{game}-trace-{stage}-{hero}-{attack}-{fx}"
                    log = run(name, -44, stage, hero, game, fx, attack)
                    rows = [line for line in log.splitlines() if line.startswith("sim ")]
                    assert len(rows) == 320, (name, len(rows))
                    traces.append(rows)
                for off, on in zip(*traces):
                    assert off == on, (name, off, on)
print((checked - before_traces) // 2, "paired gameplay tests passed")
