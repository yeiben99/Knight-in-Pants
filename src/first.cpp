#define NOMINMAX
#include <windows.h>
#include "game.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern U engine;
U alloc(U);
U run(U addr, U a = 0, U b = 0, U c = 0, U d = 0, U e = 0, U f = 0);
void firstSound(const char *);

namespace {
U bgm[7];
}

void startFirst(int stage, int hero, bool fromSelection, bool title) {
    std::memset(bgm, 0, sizeof(bgm));
    // Canvas, Graphics and the backing store normally created by EAGLView.
    U w = alloc(0x7c);
    run(0x89c8, w);
    run(0x8bb4, w, 480);
    run(0x8bc4, w, 320);
    engine = M(w + 4);
    U view = alloc(0x800);
    run(0x8cd0, engine, view);
    M(w + 0x34) = view;
    game = alloc(0x148);
    run(0x3aae0, game);
    M(game + 0x80) = view;
    M(view + 0x4c) = game;
    M(view + 0x50) = w;
    M(view + 0xa4) = 480;
    M(view + 0xa8) = 320;
    U allocator = view + 0xe8;
    run(0x4e9a8, allocator);
    M(engine + 0x28c) = allocator;
    run(0x4d0b8, engine + 16, allocator);

    // Makaimura::init defaults, with selection supplied by the desktop menu.
    M(game + 0x14) = w;
    B(game + 4) = B(game + 0x108) = 1;
    run(0x26f8c, game, 480, 320);
    run(0xb754, M(game + 0x18), 7, 26);
    M(game + 0x100) = 120;
    M(game + 0x104) = 40;
    M(game + 0x84) = M(game + 0x88) = 3;
    M(game + 0x8c) = -1;
    M(game + 0xf0) = activeOptions().music;
    M(game + 0xf4) = activeOptions().effects;
    M(game + 0x98) = hero;
    M(game + 0x20) = gameLanguage();
    M(game + 0x2c) = mode;
    B(game + 0x37) = (stage == 0 || stage == 6 || stage == 7) && mode != 4;
    for (U i = 0; i < touchPadI.size(); ++i) {
        M(game + 0x10c + i * 8) = touchPadI[i].x;
        M(game + 0x110 + i * 8) = touchPadI[i].y;
    }
    loadRanks();
    M(game + 0xf8) = stage;
    M(game + 0xfc) = stageLimit();
    // The map request is consumed once by GameStatePlay::start at 0x2f204.
    B(game + 0x10a) = fromSelection;
    U mgr = M(game + 0x10);
    run(0x9334, mgr, engine, 8, 14, 161, 75);
    run(0xa094, mgr, 120);
    run(0xa098, mgr, 40);
    run(0x4cc18, engine + 16, 480, 320, 480, 0);
    run(0x4cbb4, engine + 16, 0, 0, 480, 320);
    if (title)
        return;
    play = alloc(0x5564);
    M(game + 0x94) = play;
    run(0x27228, play, game);
    run(0x2e2f0, play);
}

U firstState() {
    return M(play + 0x1ac);
}
U firstStage() {
    return isIntro() ? 0u : std::min(M(play + 0x198), 5u);
}
U firstLives() {
    return M(play + 0x1f8);
}

U tickFirst() {
    U result = run(0x30454, play);
    run(0x33dd4, play);
    ++frame;
    return result;
}

bool firstHook(U addr) {
    U &a = r[0], b = r[1], d = r[3];
    switch (addr) {
    case 0x77f18: // GameStatePlay::drawString reads the inline ASCII CFStrings.
        if (a < 0x84838 || a >= 0x862b8 || M(a + 4) != 0x7c8)
            return false;
        if (b == M(0x82eb0)) // length
            a = M(a + 12);
        else if (b == M(0x830d0)) // characterAtIndex:
            a = r[2] < M(a + 12) ? B(M(a + 8) + r[2]) : 0;
        else
            return false;
        break;
    case 0x77fc0:
        a = std::rand();
        break;
    case 0x77fcc:
        std::srand(a);
        break;
    case 0x77e50: // AudioServicesPlaySystemSound
    case 0x77fb8: // printf
    case 0x77fbc: // puts
        a = 0;
        break;
    case 0xaa1c: // ScratchPad::read
        a = scratch(a);
        break;
    case 0xa89c: // ScratchPad::write
        writeScratch(b, a);
        a = 0;
        break;

    case 0x1636c: // MyButton::draw
    case 0x15d28: // MyKey::draw
        if (showTouch)
            return false;
        break;
    case 0x15f30: {
        bool enabled = B(a + 0x37d);
        B(a + 0x378) = enabled && keys[VK_LEFT];
        B(a + 0x379) = enabled && keys[VK_UP];
        B(a + 0x37a) = enabled && keys[VK_RIGHT];
        B(a + 0x37b) = enabled && keys[VK_DOWN];
        break;
    }
    case 0x16404: {
        bool held = (a == M(play + 0x58) && keys['X']) || (a == M(play + 0x5c) && keys['Z']) ||
                    (a == M(play + 0x60) && keys['C']);
        held = held && B(a + 0x7e);
        bool was = B(a + 0x7c);
        M(a + 0x78) = held;
        B(a + 0x7c) = held;
        B(a + 0x7d) = held && !was;
        break;
    }
    case 0xb778: // The desktop menu loads its SE clips on demand.
        if (!titleLoaded())
            return false;
        break;
    case 0xb7f0: // Sound::playSE, fixed-width names from seFileName_play
        if (b < 26 && !test)
            firstSound((char *)mem + 0x87f9a + b * 10);
        break;
    case 0xb380: // Sound::readBGM
        if (d < 7)
            bgm[d] = b;
        break;
    case 0xb4b8: // Sound::playBGM
        if (M(a + 0xc) == b)
            break;
        M(a + 0xc) = b;
        B(a + 0x14) = r[2];
        M(a + 0x1c) = d;
        if (b < 7 && bgm[b]) {
            const char *name = (char *)&B(bgm[b]);
            if (test)
                std::fprintf(stderr, "song %s\n", name);
            firstMusic(name, r[2] != 0);
        }
        break;
    case 0xb7cc: // Sound::stopBGM
        M(a + 0xc) = -1;
        music(0);
        break;
    default:
        return false;
    }
    return true;
}
