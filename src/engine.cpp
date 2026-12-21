#define NOMINMAX
#include <windows.h>

#include "core.h"
#include "dispatch.inc"
#include "first.inc"
#include <cmath>
#include "game.h"
#include <GL/gl.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
using namespace std;
U r[16], v[64], recent[256], cursor;
alignas(16) unsigned char mem[67108864];
bool N, Z, C, V;
U game, play, heap, frame, engine;
bool firstGame = builtGames == 1;
GameOptions gameOptions[2];
PadLayout touchPad = defaultPad, touchPadI = defaultPadI;
MapView mapView, previousMap;
void startFirst(int, int, bool, bool);
static U titleScene;
static bool titleFirst;
static U titleLeadIn;
bool titleLoaded() { return titleScene && titleFirst == firstGame; }
U firstStage(), firstState(), firstLives(), tickFirst();
bool firstHook(U);
bool test = false;
MobileViews views, previousViews;
static constexpr int openingStep = 2;
static int openingStepsLeft() {
    // The text is done once its bottom edge passes -160 (strictly).
    const int distance = views.openingY + views.openingHeight / 2 + 160;
    return distance < 0 ? 0 : distance / openingStep + 1;
}
map<U, U> allocated;
multimap<U, U> reusable;
bool keys[256];
int track[16];
map<string, U> files;
map<U, U> lengths;
void fail(U a) {
    if (!test)
        freopen("error.log", "w", stderr);
    fprintf(stderr, "FAIL %x tick %u\n", a, frame);
    for (int i = 0; i < 16; ++i)
        fprintf(stderr, "r%d=%x ", i, r[i]);
    for (int i = 40; i > 0; i--)
        fprintf(stderr, " %x", recent[(cursor - i) & 255]);
    fprintf(stderr, "\n");
    fflush(stderr);
    if (!test)
        MessageBoxW(nullptr, L"El motor se ha detenido. Consulta error.log en la carpeta del juego.",
                    L"Gold Knights I + II", MB_ICONERROR);
    exit(1);
}
U alloc(U n) {
    auto found = reusable.find(n);
    if (found != reusable.end()) {
        U p = found->second;
        reusable.erase(found);
        allocated[p] = n;
        memset(mem + p, 0, n);
        return p;
    }
    if (heap >= 0x3e00000 || n > 0x3e00000 - heap)
        fail(n);
    U p = heap;
    allocated[p] = n;
    heap += (n + 31) & ~15u;
    return p;
}
char *str(U a) {
    if (a >= sizeof(mem))
        fail(a);
    return (char *)mem + a;
}
U resource(string name) {
    if (files.count(name))
        return files[name];
    if (name.find_first_of("/\\:") != string::npos)
        return 0;
    auto f = fopen(((firstGame ? "data1/" : "data/") + name).c_str(), "rb");
    if (!f) {
        fprintf(stderr, "missing %s\n", name.c_str());
        return 0;
    }
    fseek(f, 0, SEEK_END);
    U len = ftell(f);
    rewind(f);
    U p = alloc(len + 4);
    if (fread(mem + p, 1, len, f) != len)
        fail(p);
    fclose(f);
    files[name] = p;
    lengths[p] = len;
    return p;
}
char *stringAt(U a) {
    return str((firstGame ? (a >= 0x84838 && a < 0x862b8) : (a >= 0xc72c8 && a < 0xcb698)) ? M(a + 8) : a);
}
// UIKit's scrol (0x70ec0). The map and icon share the displacement,
// but only the map's origin includes the (30,-70) image offset.
void MapView::scroll() {
    if (phase == 0) {
        if (dx < -680) {
            phase = 1;
            return;
        }
        dx -= 6;
        if (dx <= -480)
            dy += 6;
    } else if (phase == 1) {
        if (--wait <= 0)
            phase = 2;
    } else if (x + dx < 240) {
        dx += 6;
        if (dx <= -480)
            dy -= 6;
    } else {
        dx = 240 - x;
    }
}
U send(U a, U b, U c, U d) {
    string sel = str(b);
    if (test && getenv("GK_TRACE") && sel != "getState" && sel != "isHidden" && sel != "length" &&
        sel != "characterAtIndex:" && sel != "release" && sel != "retain" && sel != "mainBundle" &&
        sel != "bytes" && sel.find("stringWith") != 0 && sel.find("pathFor") != 0 &&
        sel.find("dataWith") != 0)
        fprintf(stderr, "%u %s %x %x %x\n", frame, sel.c_str(), a, c, d);
    if (!firstGame) {
        if (sel == "initWorldMap")
            previousMap = mapView = {};
        else if (sel == "initIcon:posX:posY:") {
            mapView.player = min(c, 4u);
            mapView.x = I(d);
            mapView.y = I(M(r[13]));
        } else if (sel == "animationIcon")
            ++mapView.animation;
        else if (sel == "scrol")
            mapView.scroll();
    }

    if (sel == "showMessage:") {
        views.tipGroup = 0;
        views.tipIndex = c;
    }
    if (sel == "showBossMessage:number:") {
        views.tipGroup = c + 1;
        views.tipIndex = d;
    }
    if (test && !firstGame && (sel == "showMessage:" || sel == "showBossMessage:number:"))
        fprintf(stderr, "map tip %d/%d tick %u\n", views.tipGroup, views.tipIndex, frame);
    if (sel == "getFlag:")
        return c < (firstGame ? 6u : 8u) && (upgrades & (1u << c));
    if (sel == "getLanguage")
        return gameLanguage();
    if (sel == "getVolume_BGM")
        return activeOptions().music;
    if (sel == "getVolume_SE")
        return activeOptions().effects;
    if (sel == "getVib")
        return activeOptions().vibration;
    // TextView in both US releases advances its center by two points per simulation step.
    if (sel == "initOpening:") {
        views.openingY = 600;
        views.openingHeight = firstGame ? 780 : c ? 788 : 778;
    }
    if (sel == "moveOpeningText")
        views.openingY -= openingStep;
    if (sel == "endOpening")
        return openingStepsLeft() == 0;
    if (sel == "releaseOpeningText")
        views.openingHeight = 0;
    if (sel == "initEnding:") {
        views.credits = 0;
        views.height = firstGame ? 844 : language == 0 ? 850 : language == 2 ? 840 : 788;
    }
    if (sel == "moveEndingText" && views.credits >= 0)
        views.credits += 2;
    if (sel == "endEnding" && views.credits > 480 + views.height) {
        views.credits = -1;
        return 1;
    }
    if (sel == "showLancelotText:language:") {
        views.lancelot = c ? 1 : 0;
        views.opacity = 0;
    }
    if (sel == "addLancelotTextAlpha")
        views.opacity = min(255, views.opacity + 51);
    if (sel == "erasesLancelotText")
        views.lancelot = -1;
    if (sel == "setScore:")
        views.score = c;
    if (sel == "setPlayerType:")
        views.endingHero = c;
    if (sel == "setMode:")
        views.endingMode = c;
    if (sel == "readBG:" && c < 4)
        views.background = c;
    if (sel == "getFlag_decideYes")
        return views.decision == 1;
    if (sel == "getFlag_decideNo")
        return views.decision == 2;
    if (sel == "showReplayButton")
        views.replayButton = true;
    if (sel == "erasesReplayButton")
        views.replayButton = false;
    if (sel == "setSpeed:") {
        float speed;
        memcpy(&speed, &c, 4);
        if (speed > 0 && speed <= 1)
            views.speed = max(1, int(255 * speed + .5f));
    }
    if (sel == "in") {
        views.fade = 255;
        views.direction = -1;
    }
    if (sel == "out") {
        views.fade = 0;
        views.direction = 1;
    }
    if (sel == "setColor:green:blue:") {
        auto component = [](U x) {
            float f;
            memcpy(&f, &x, 4);
            return f >= 1 ? 255u : 0u;
        };
        views.tint = (component(c) << 16) | (component(d) << 8) | component(M(r[13]));
    }
    if (sel == "mainBundle")
        return 1;
    if (sel == "stringWithUTF8String:" || sel == "stringWithCString:encoding:" ||
        sel == "dataWithContentsOfFile:")
        return c;
    if (sel == "pathForResource:ofType:")
        return resource(string(stringAt(c)) + "." + stringAt(d));
    if (sel == "bytes" || sel == "retain" || sel == "autorelease" || sel == "init")
        return a;
    if (!firstGame && a >= 0xc72c8 && a < 0xcb698 && M(a + 4) == 0x7c8) {
        if (sel == "length")
            return M(a + 12);
        if (sel == "characterAtIndex:")
            return c < M(a + 12) ? B(M(a + 8) + c) : 0;
    }
    // Mobile drawString also constructs NSStrings from the inline C tables,
    // including the eight consecutive frames of the Game Over lettering.
    if (a && a < (firstGame ? 0x98000u : 0xcfa50u) && (sel == "length" || sel == "characterAtIndex:")) {
        const char *s = str(a);
        size_t n = strnlen(s, 256);
        return sel == "length" ? U(n) : (c < n ? B(a + c) : 0);
    }
    if (sel == "length")
        return lengths[a];
    if (sel == "getState")
        return views.direction ? (views.direction > 0 ? 2 : 1) : 3;
    if (sel == "isHidden")
        return 1;
    if (sel == "alloc" || sel == "new")
        return alloc(1024);
    return 0;
}
// The two Effect vtables identify render-only impact objects. Never
// change the object's scale, culling bounds, attack arcs or hit detection.
U impactDrawScale(U object, U scale) {
    if (!limitedFX || object >= sizeof(mem) - 0x218 ||
        M(object) != (firstGame ? 0x78718u : 0xc5528u))
        return scale;
    const U kind = M(object + (firstGame ? 0x20c : 0x214));
    if (kind != 1 && kind != 3 && kind != 4)
        return scale;
    return scale / (firstGame ? 2 : 3);
}
void call(U addr) {
    addr &= ~1u;
    recent[cursor++ & 255] = addr;
    U &a = r[0], b = r[1], c = r[2], d = r[3];
    // Both mobile game loops consume startVibe durations in simulation ticks.
    // The port runs GameStatePlay directly, outside the mobile vibration pump.
    if (addr == (firstGame ? 0x26fbcu : 0x12dbcu) && I(b) > 0 && activeOptions().vibration && !test &&
        !replaying)
        rumbleController(min(b, 18u) * 1000 / 18);
    if (firstGame) {
        // The stamp waits for the second actor in demo1. demo2 has only
        // the lead actor and no second spawn. Keep its map script running.
        if (addr == 0x45820 && state() == 3 && rawStage() == 7 && M(a + 4) == M(play + 0x22a0)) {
            U script = M(play + 0x47b8) + 0xf388, previous = M(script);
            nativeFirst(addr);
            if (M(script) == 15)
                M(script) = previous;
            return;
        }
        if (firstHook(addr))
            return;
        if (addr < 0x77cfc || addr >= 0x78000)
            return nativeFirst(addr);
        addr = firstImport(addr);
    } else if (addr == 0x52ac) {
        writeScratch(b, a);
        a = 0;
        return;
    } else if (addr == 0x58e0) {
        a = scratch(a);
        return;
    } else if (!showTouch && (addr == 0x60c14 || addr == 0x60ca8 || addr == 0x61130 || addr == 0x61360)) {
        // Drawing methods of the touch buttons and virtual joystick.
        return;
    }
    switch (addr) {
    case 0xb2f88: {
        double seconds = frame / 18.0;
        memcpy(r, &seconds, 8);
        return;
    }
    case 0xb2ec4:
    case 0xb2f3c: {
        float x;
        memcpy(&x, &a, 4);
        x = addr == 0xb2ec4 ? std::cos(x) : std::sin(x);
        memcpy(&a, &x, 4);
        return;
    }
    case 0xb2e74:
        a = send(a, b, c, d);
        return;
    case 0xb2e7c: {
        const U bytes = titleScene && !strcmp(str(c), "center") ? 8 : 16;
        if (a > sizeof(mem) - bytes)
            fail(a);
        memset(mem + a, 0, bytes);
        if (titleScene && !strcmp(str(c), "frame")) {
            const float size[] = {480, 320};
            memcpy(mem + a + 8, size, sizeof size);
        }
        return;
    }
    case 0xb2f1c:
        a = alloc(a);
        return;
    case 0xb2f10: {
        auto it = allocated.find(a);
        if (it != allocated.end()) {
            reusable.emplace(it->second, a);
            allocated.erase(it);
        }
        return;
    }
    case 0xb2f64:
    case 0xb2f6c:
        return;
    case 0xb2f2c:
        if (a >= sizeof(mem) || c > sizeof(mem) - a)
            fail(a);
        memset(mem + a, b, c);
        return;
    case 0xb2f24:
    case 0xb2f28:
        if (a >= sizeof(mem) || b >= sizeof(mem) || c > sizeof(mem) - max(a, b))
            fail(a);
        memmove(mem + a, mem + b, c);
        return;
    case 0xb2f30:
        for (U i = 0; i < c; i++)
            B(a + i) = B(b + i % 16);
        return;
    case 0xb2f74:
        a = b ? I(a) / I(b) : 0;
        return;
    case 0xb2f80:
        a = b ? I(a) % I(b) : 0;
        return;
    case 0xb2f84:
        a = b ? a / b : 0;
        return;
    case 0xb2f70: {
        L n = (Q(b) << 32) | a, t = (Q(d) << 32) | c;
        wide(a, r[1], t ? n / t : 0);
        return;
    }
    case 0xb2c60:
        // Do not pass UTF-16 NSStrings or their format placeholders to stdio.
        if (!firstGame && test && frame < 5 && a >= 0xc72c8 && a < 0xcb698 && M(a + 8) < 0xad628)
            fprintf(stderr, "LOG %s\n", stringAt(a));
        return;
    case 0xb2c50: // UIImagePNGRepresentation for the discontinued social export
    case 0x2d740: // iOS image export
        a = 0;
        return;
    case 0xb2f40: // iOS social sharing text has no desktop consumer.
        B(a) = 0;
        a = 0;
        return;
    case 0x6970: // The desktop menu loads its SE clips on demand.
        if (!titleScene)
            native(addr);
        return;
    case 0x6ab0:
        if (!test)
            sound(b + 1);
        return;
    case 0x6834:
        if (d < 16)
            track[d] = titleScene && !strcmp(str(b), "makai2_open3b") ? 100 :
                       str(b)[7] == 'm' ? atoi(str(b) + 8) : 101;
        return;
    case 0x69c4:
        if (test)
            fprintf(stderr, "song %d\n", track[b % 16]);
        if (b < 16)
            music(track[b], c == 1);
        return;
    case 0x6a8c:
        music(0);
        return;

    // Direction pad and three action buttons in the original play object.
    case 0x61530:
        B(a + 0x228) = keys[VK_LEFT];
        B(a + 0x229) = keys[VK_UP];
        B(a + 0x22a) = keys[VK_RIGHT];
        B(a + 0x22b) = keys[VK_DOWN];
        B(a) = keys[VK_DOWN] || keys[VK_UP];
        return;
    case 0x60dec: {
        bool held = (a == M(play + 0xa8) && keys['X']) || (a == M(play + 0xac) && keys['Z']) ||
                    (a == M(play + 0xb0) && keys['C']);
        bool was = B(a + 0x7c) || B(a + 0x7d);
        M(a + 0x78) = held;
        B(a + 0x7c) = held && was;
        B(a + 0x7d) = held && !was;
        return;
    }
    default:
        if (addr >= 0xb2be4 && addr < 0xb3000) {

            if (graphics(addr))
                return;
            if (test)
                fail(addr);
            a = 0;
            return;
        }
        native(addr);
    }
}
U run(U addr, U a = 0, U b = 0, U c = 0, U d = 0, U e = 0, U f = 0) {
    r[0] = a;
    r[1] = b;
    r[2] = c;
    r[3] = d;
    M(r[13]) = e;
    M(r[13] + 4) = f;
    U sp = r[13];
    call(addr);
    if (r[13] != sp)
        fail(addr);
    return r[0];
}
static void storePadLayout() {
    for (U i = 0; i < 5; ++i) {
        M(game + 0x6c + 4 * i) = touchPad[i].x;
        M(game + 0x80 + 4 * i) = touchPad[i].y;
    }
}
void applyPadLayout() {
    if (!play)
        return;
    if (firstGame) {
        for (U i = 0; i < touchPadI.size(); ++i) {
            U obj = M(play + 0x58 + i * 4);
            M(game + 0x10c + i * 8) = touchPadI[i].x;
            M(game + 0x110 + i * 8) = touchPadI[i].y;
            if (obj)
                run(i == 4 ? 0x162cc : 0x16658, obj, touchPadI[i].x, touchPadI[i].y);
        }
        return;
    }
    storePadLayout();
    // Same button and stick setters used by the original reset at 0x20fdc.
    for (U i = 0; i < 5; ++i) {
        U obj = M(play + 0xa8 + 4 * i);
        if (obj)
            run(i == 4 ? 0x610a4 : 0x61040, obj, touchPad[i].x, touchPad[i].y);
    }
}
static void initEngine(int stage, int hero, bool fromSelection, bool title) {
    titleScene = play = 0;
    clearGameTextures();
    frame = cursor = 0;
    previousViews = views = {};
    previousMap = mapView = {};
    if (!title)
        recordStart(stage, hero, fromSelection);
    // GameStateSelect::exe (I 35ea6, II 2720c) enters an internal scene before the map.
    if (fromSelection && !stage && !mode) {
        stage = 6 + (firstGame ? hero : 0);
        fromSelection = false;
    }
    heap = 0x100000;
    allocated.clear();
    reusable.clear();
    memset(r, 0, sizeof(r));
    memset(v, 0, sizeof(v));
    memset(track, 0, sizeof(track));
    memset(mem, 0, sizeof(mem));
    files.clear();
    lengths.clear();
    const size_t imageSize = firstGame ? 0x98000 : 0xcfa50;
    FILE *file = fopen(firstGame ? "first.dat" : "game.dat", "rb");
    if (!file || fread(mem, 1, imageSize, file) != imageSize)
        fail(0);
    fclose(file);
    heap = 0x100000;
    r[13] = 0x3ffff00;
    if (firstGame)
        return startFirst(stage, hero, fromSelection, title);
    // Rebuild the canvas, game and display objects normally owned by EAGLView.
    U w = alloc(0x64);
    run(0x3594, w);
    run(0x377c, w, 480);
    run(0x378c, w, 320);
    engine = M(w + 4);
    M(engine + 0x2f4) = M(w + 0x1c) = alloc(0x800);
    game = alloc(0x1a0);
    run(0x2b7e8, game);
    U view = M(w + 0x1c);
    M(view + 0x70) = game;
    M(view + 0x74) = w;
    M(game + 0x58) = view;
    storePadLayout();
    M(view + 0xd0) = 480;
    M(view + 0xd4) = 320;
    U allocator = alloc(4);
    run(0x7a93c, allocator);
    M(engine + 0x28c) = allocator;
    run(0x7904c, engine + 16, allocator);
    M(game + 0x14) = w;
    M(game + 8) = 480;
    M(game + 12) = 320;
    M(game + 0x188) = 120;
    M(game + 0x18c) = 40;
    M(game + 0x10c) = M(game + 0x114) = -1;
    M(game + 0x110) = 3;
    M(game + 0x178) = activeOptions().music;
    M(game + 0x17c) = activeOptions().effects;
    M(game + 0x180) = stage;
    M(game + 0x184) = stageLimit();
    // The mobile selection requests the map at 0x27206. The stage 1
    // intro takes the equivalent path through 0x20d78.
    B(game + 0x192) = fromSelection;
    M(game + 0x120) = hero;
    M(game + 0xa8) = mode;
    M(game + 0x9c) = gameLanguage();
    loadRanks();
    U mgr = M(game + 16);
    run(0x3ed4, mgr, engine, 8, 15, 168, 78);
    run(0x4c18, mgr, 120);
    run(0x4c1c, mgr, 40);
    run(0x78bac, engine + 16, 480, 320, 480, 0);
    run(0x78b48, engine + 16, 0, 0, 480, 320);
    if (title)
        return;
    // Construct GameStatePlay directly, using the native menu selection.
    play = alloc(0x6180);
    M(game + 0x11c) = play;
    M(game + 0x10c) = 3;
    run(0x131ac, play, game);
    run(0x1da34, play);
}

void start(int stage, int hero, bool fromSelection) {
    initEngine(stage, hero, fromSelection, false);
}

static void updateTitle() {
    run(firstGame ? 0x36cec : 0x27bc0, titleScene);
}

// During a fade the native title update only advances the scene animation.
// Do not draw, send input or advance the simulation clock while seeking.
static void advanceTitleBackground(U steps) {
    for (U i = 0; i < steps; ++i)
        updateTitle();
}

void startTitle(bool opening) {
    initEngine(0, 0, false, true);
    if (opening || titleFirst != firstGame)
        titleLeadIn = 0;
    titleFirst = firstGame;
    titleScene = alloc(firstGame ? 0x5f0 : 0x118);
    if (firstGame) {
        M(game + 0x84) = M(game + 0x88) = 1;
        B(game + 0x108) = opening;
        M(game + 0x94) = titleScene;
        run(0x35fbc, titleScene, game);
        run(0x363ec, titleScene);
    } else {
        M(game + 0x10c) = M(game + 0x110) = 1;
        B(game + 0x190) = opening;
        M(game + 0x11c) = titleScene;
        run(0x2723c, titleScene, game);
        run(0x27688, titleScene);
    }
    // Returning from gameplay rebuilds the scene directly in menu mode.
    // Reuse the point reached by this game's localized opening.
    if (!opening)
        advanceTitleBackground(titleLeadIn);
    previousViews = views;
}

// Exercise the translated clear routine, including its eligibility and write checks.
bool testStageClear() {
    // The first game's fourth stage has a distinct exit.
    return test && run(firstGame ? 0x35004 : 0x23dbc, play, firstGame && rawStage() == 3 ? 1 : 0) == 1;
}
void testClearMatrix() {
    if (!test)
        return;
    const U player = M(play + (firstGame ? 0x22a0 : 0x21ac));
    const U limit = game + (firstGame ? 0xfc : 0x184);
    for (U stage = 0; stage <= 8; ++stage) {
        if (stage >= 6 && (firstGame || stage != 8))
            continue;
        for (U previous : {stage == 8 ? 2u : stage + 1, 6u})
            for (U status : {0, 1, 2, 5, 7, 8})
                for (U mode : {0, 2}) {
                    M(play + (firstGame ? 0x198 : 0x5d4)) = stage;
                    M(play + (firstGame ? 0x1ac : 0x5ec)) = 2;
                    M(player + (firstGame ? 0x1ec : 0x20c)) = status;
                    M(limit) = previous;
                    U result = run(firstGame ? 0x35004 : 0x23dbc, play, mode);
                    fprintf(stderr, "clear %u %u %u %u %u %u %u\n", stage, previous, status, mode, result,
                            state(), M(limit));
                }
    }
}
void testImpact(int kind) {
    if (!test || kind < 0 || kind >= (firstGame ? 24 : 36))
        return;
    if (firstGame) {
        const U player = M(play + 0x22a0);
        // Model impacts and atlas animations use different base scales.
        M(r[13] + 8) = M(r[13] + 12) = M(r[13] + 20) = 0;
        M(r[13] + 16) = kind == 1 || kind == 4 || kind == 6 || kind == 16 || kind == 20 ? 256 : 4096;
        run(0x32aec, play, kind, M(player + 4) + 60, M(player + 8) - 70, 0, 1);
        return;
    }
    U player = M(play + 0x21ac);
    M(r[13] + 8) = M(r[13] + 12) = M(r[13] + 16) = 0;
    run(0x1b830, play, kind, M(player + 4) + 60, M(player + 8) - 70, M(player + 12), 1);
}
U stageNumber() {
    if (firstGame)
        return firstStage();
    U n = M(play + 0x5d4);
    return n == 8 ? 1 : n == 6 ? 0 : min(n, 5u);
}
U state() {
    return firstGame ? firstState() : M(play + 0x5ec);
}
U lives() {
    return firstGame ? firstLives() : M(play + 0x5ecc);
}
int gameLanguage() {
    const int codes[] = {4, 0, 1, 2, 3}, codes2[] = {2, 0, 1, 0, 0};
    return firstGame ? codes[language] : codes2[language];
}
int rawStage() {
    return M(play + (firstGame ? 0x198 : 0x5d4));
}
bool isIntro() {
    return rawStage() == 6 || (firstGame && rawStage() == 7);
}
U scoreNow() {
    return M(play + (firstGame ? 0x1f4 : 0x5ec8));
}
U timeLeft() {
    U p = play + (firstGame ? 0x278 : 0x5ed4);
    return M(p + 4) * 60 + M(p);
}
void testNearDoor() {
    if (!test)
        return;
    U player = M(play + (firstGame ? 0x22a0 : 0x21ac));
    U door = M(M(play + (firstGame ? 0x47b8 : 0x5008)) + (firstGame ? 0xf398 : 0x16da4));
    M(player + 4) = door - 120;
    M(player + (firstGame ? 0x270 : 0x294)) = door - 100;
}
static void advanceFade() {
    if (views.direction) {
        views.fade = clamp(views.fade + views.direction * views.speed, 0, 255);
        if (!views.fade || views.fade == 255)
            views.direction = 0;
    }
}

bool tickTitle(bool skip) {
    previousViews = views;
    // Skip stops the text but leaves the camera on its opening path. Seek
    // on the last fade-out step, before the native menu becomes interactive.
    if (views.openingHeight && views.direction > 0 && views.fade + views.speed >= 255) {
        const int remaining = openingStepsLeft();
        titleLeadIn = frame + remaining;
        advanceTitleBackground(remaining);
        views.openingY -= remaining * openingStep;
    }
    advanceFade();
    U key = game + (firstGame ? 0x34 : 0xb0);
    B(key) = skip;
    beginFrame();
    updateTitle();
    run(firstGame ? 0x37a94 : 0x28d48, titleScene);
    endFrame();
    B(key) = 0;
    ++frame;
    const bool ready = M(titleScene + (firstGame ? 0x53c : 0xd4)) == 1;
    if (ready)
        views.openingHeight = 0;
    return ready;
}

U tick(bool skipMap) {
    // Snapshot once per simulation step, never once per presentation.
    previousMap = mapView;
    previousViews = views;
    recordTick(skipMap);
    advanceFade();
    if (state() == 4) {
        ++views.over;
    } else {
        views.over = views.decision = 0;
        views.yes = true;
    }
    beginFrame();
    if (skipMap && state() == 0)
        M(play + (firstGame ? 0x540c : 0x5ee8)) = firstGame ? 4 : 2;
    U result;
    if (firstGame)
        result = tickFirst();
    else {
        result = run(0x1f8a0, play);
        run(0x25820, play);
        ++frame;
    }
    saveRanks();
    endFrame();
    return result;
}
