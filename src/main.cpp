#define NOMINMAX
#include <windows.h>

#include "game.h"
#include <GL/gl.h>
#include "controllers.h"
#include <mmsystem.h>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

bool fullscreen = false, limitedFX = true, vsync = true, swapSupported = false;
bool originalAspect = false, showTouch = false, integerScale = false;
int language = 1, setting = 0, cadence = 0, monitorHz = 60, resolution = 0;
int optionRow = 0, padIndex = 0;
int pauseRow = 0, titleRow = 0;
ActionList menuActions(Screen screen) {
    ActionList rows;
    if (screen == Screen::TitleMenu) {
        rows.add(Action::Play);
        rows.add(Action::Story);
        rows.add(Action::Extras);
    } else {
        rows.add(Action::Resume);
        if (play && state() == 2)
            rows.add(Action::Retry);
        if (!firstGame) {
            rows.add(Action::SaveReplay);
            rows.add(Action::Upgrades);
        }
        rows.add(Action::Help);
    }
    rows.add(Action::Options);
    rows.add(Action::Settings);
    if (screen == Screen::Paused)
        rows.add(Action::Exit);
    return rows;
}
bool movingPad = false;
constexpr int widths[] = {0, 1920, 2560, 3840};
bool japaneseI = false;
float scrollText = 0;
void output() {
    const bool native = resolution == nativeResolution || (integerScale && !resolution);
    const int w = native ? (originalAspect ? 480 : 569) : widths[resolution];
    if (!beginOutput(w, native ? 320 : w * 9 / 16)) {
        resolution = 0;
        integerScale = false;
    }
}
Screen returnPage = Screen::Title;
bool confirmYes = false, resetFailed = false;
using namespace std;
extern U run(U, U, U, U, U, U, U);
namespace {
HWND window;
HDC dc;
bool quit = false, focused = true, muted = false;
Controls controls = Controls::Keyboard;
int stage = 0, hero = 0;
// Keep the II campaign choice independent of temporary extras and replays.
int preferredModeII = 0;
int logoTicks = 0;
bool skipOpening = false;
Screen extrasParent = Screen::Select;
Screen page = Screen::Title;
PadPosition beforeMove{};
bool extendShot = false;
bool held[256], pressed[256], lastPad[256], mouseHeld[256]{};
bool padState[256]{};
int pendingBind = 0;
int inputCode(int code, bool pad) {
    // Menus, playback and continue prompts always retain their original navigation.
    return page == Screen::Game && !replaying && state() != 4 ? bindings.action(code, pad) : code;
}
void pressInput(int code, bool pad) {
    if (capturing) {
        if ((!pad && code == VK_ESCAPE) || (pad && code == VK_TAB))
            pendingBind = -1;
        else if (!pendingBind && pad == bindPad && bindable(code, pad))
            pendingBind = code;
        return;
    }
    if (int logical = inputCode(code, pad))
        pressed[logical] = true;
}
void samplePad() {
    controls = !test && pollController(padState) ? controllerFamily() : Controls::Keyboard;
    for (int i = 0; i < 256; i++) {
        if (padState[i] && !lastPad[i]) pressInput(i, true);
        lastPad[i] = padState[i];
    }
}
void poll() {
    for (int i = 0; i < 256; i++)
        keys[i] = mouseHeld[i] || pressed[i];
    for (int i = 0; i < 256; ++i) {
        if (held[i]) keys[inputCode(i, false)] = true;
        if (padState[i]) keys[inputCode(i, true)] = true;
    }
    keys[0] = false;
    // The original checks the held flag on the tick after the first press.
    bool tapped = pressed['X'];
    keys['X'] |= extendShot;
    extendShot = tapped;
    keys[VK_LEFT] |= keys['A'];
    keys[VK_RIGHT] |= keys['D'];
    keys[VK_UP] |= keys['W'];
    keys[VK_DOWN] |= keys['S'];
    keys['Z'] |= keys[VK_SPACE];
}
void readMonitor() {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi) &&
        EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
        monitorHz = int(mode.dmDisplayFrequency);
}
using Interval = BOOL(WINAPI *)(int);
Interval swapInterval;
void applySync() {
    swapSupported = swapInterval && swapInterval(vsync ? 1 : 0);
}
void writeSettings(FILE *f) {
    fprintf(f, "v4 %d %d %d %d %d %d %d %d %d %d %d\n", language, cadence, vsync, muted, limitedFX, firstGame,
            fullscreen, resolution, int(soundtrack()), originalAspect, showTouch);
    for (auto &options : gameOptions)
        fprintf(f, "%d %d %d\n", options.music, options.effects, options.vibration);
    auto writePad = [&](const PadLayout &layout) {
        for (int i = 0; i < 5; ++i) {
            auto p = movingPad && &layout == &activePad() && i == padIndex ? beforeMove : layout[i];
            fprintf(f, "%d %d\n", p.x, p.y);
        }
    };
    writePad(touchPad);
    fprintf(f, "gk2Mode %d\n", preferredModeII);
    // Keep existing v4 preferences readable. Older files stop at gk2Mode.
    fprintf(f, "gk1Pad\n");
    writePad(touchPadI);
    fprintf(f, "gk1Japanese %d\n", japaneseI);
    fprintf(f, "integerScale %d\nkeys", integerScale);
    for (int code : bindings.keyboard) fprintf(f, " %d", code);
    fprintf(f, "\npad");
    for (int code : bindings.pad) fprintf(f, " %d", code);
    fprintf(f, "\n");
}
void savePrefs() {
    if (test)
        return;
    FILE *f = fopen("settings.ini", "w");
    if (!f)
        return;
    writeSettings(f);
    fclose(f);
}
// Keep each hero's weapon upgrade while browsing, but only pass the
// selected hero's flag to the engine and the active save profile.
U weaponChoices = 0;
void selectHero(int choice) {
    hero = choice;
    upgrades = (upgrades & ~6u) | (weaponChoices & (2u << hero));
    stage = min(stage, stageLimit() - 1);
}
void cycleMode(int direction) {
    // Skeleton is Arthur-only. Browsing through it shouldn't lose the second hero.
    static int previousHero = 0;
    if (skeletonMode())
        selectHero(previousHero);
    mode = (mode + direction + modeCount()) % modeCount();
    if (skeletonMode()) {
        previousHero = hero;
        selectHero(0);
    }
}
void rememberCampaignMode() {
    if (!firstGame && mode <= 1 && preferredModeII != mode) {
        preferredModeII = mode;
        savePrefs();
    }
}
bool readSettings(FILE *f) {
    int version, l, c, v, m, e, g, w, res, ost = 0, bars = 0, touch = 0;
    int n = fscanf(f, "v%d %d %d %d %d %d %d %d %d %d %d %d", &version, &l, &c, &v, &m, &e, &g, &w, &res,
                   &ost, &bars, &touch);
    if (n < 9 || version < 2 || version > 4 || res < 0 || res > nativeResolution || l < 0 || l >= 5 || c < 0 || c > 3)
        return false;
    language = l;
    cadence = c;
    resolution = res;
    vsync = v;
    muted = m;
    limitedFX = e;
    firstGame = hasGame(g != 0) ? (g != 0) : builtGames == 1;
    originalAspect = version >= 3 && bars == 1;
    showTouch = version >= 3 && touch == 1;
    for (auto &options : gameOptions) {
        int bgm, se, vib;
        options = {};
        if (version == 4 && fscanf(f, "%d%d%d", &bgm, &se, &vib) == 3 && unsigned(bgm) <= 3 &&
            unsigned(se) <= 3 && unsigned(vib) <= 1)
            options = {bgm, se, vib != 0};
    }
    auto readPad = [&](PadLayout &layout) {
        for (int i = 0; i < 5; ++i) {
            PadPosition pos;
            if (fscanf(f, "%d%d", &pos.x, &pos.y) == 2 && unsigned(pos.x) <= unsigned(480 - padSize[i]) &&
                unsigned(pos.y) <= unsigned(320 - padSize[i]))
                layout[i] = pos;
        }
    };
    touchPad = defaultPad;
    touchPadI = defaultPadI;
    if (version == 4)
        readPad(touchPad);
    int savedMode;
    preferredModeII = version == 4 && fscanf(f, " gk2Mode %d", &savedMode) == 1 && savedMode == 1 ? 1 : 0;
    char tag[16]{};
    if (version == 4 && fscanf(f, " %15s", tag) == 1 && strcmp(tag, "gk1Pad") == 0)
        readPad(touchPadI);
    int japanese = 0;
    japaneseI = fscanf(f, " gk1Japanese %d", &japanese) == 1 && japanese == 1 && hasGame(true);
    int scale = 0;
    integerScale = fscanf(f, " integerScale %d", &scale) == 1 && scale == 1;
    bindings = {};
    auto readMap = [&](const char *name, auto &map, bool pad) {
        if (fscanf(f, " %15s", tag) != 1 || strcmp(tag, name)) return;
        auto candidate = map;
        bool seen[256]{}, valid = true;
        for (int &code : candidate) {
            if (fscanf(f, "%d", &code) != 1) return;
            if (!bindable(code, pad) || seen[code]) valid = false;
            else seen[code] = true;
        }
        if (valid) map = candidate;
    };
    readMap("keys", bindings.keyboard, false);
    readMap("pad", bindings.pad, true);
    mode = firstGame ? 0 : preferredModeII;
    setGameVolume(activeOptions().music, activeOptions().effects);
    setSoundtrack(ost >= 0 && ost < int(Soundtrack::Count) ? Soundtrack(ost) : Soundtrack::Original);
    return w;
}
bool readPrefs() {
    // A saved game preference takes priority over the launcher's initial language.
    if (const char *code = std::getenv("KIP_LANGUAGE")) {
        const char *names[] = {"es", "en", "fr", "de", "it"};
        for (int i = 0; i < 5; ++i)
            if (strcmp(code, names[i]) == 0)
                language = i;
    }
    FILE *f = fopen("settings.ini", "r");
    if (!f)
        return false;
    bool full = readSettings(f);
    fclose(f);
    return full;
}
void toggle() {
    static RECT old;
    static bool maximized = false;
    const DWORD style = test ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    const DWORD visible = test ? 0 : WS_VISIBLE;
    fullscreen = !fullscreen;
    if (fullscreen) {
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
        maximized = IsZoomed(window);
        if (maximized) ShowWindow(window, SW_RESTORE);
        GetWindowRect(window, &old);
        auto r = mi.rcMonitor;
        SetWindowLongPtr(window, GWL_STYLE, WS_POPUP | visible);
        SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtr(window, GWL_STYLE, style | visible);
        SetWindowPos(window, nullptr, old.left, old.top, old.right - old.left, old.bottom - old.top,
                     SWP_NOZORDER | SWP_FRAMECHANGED);
        if (maximized) ShowWindow(window, SW_MAXIMIZE);
    }
}
void volume() {
    mute(test || muted || !focused || page == Screen::Paused || page == Screen::ConfirmExit || page == Screen::ConfirmRetry ||
         (page == Screen::Help && returnPage == Screen::Paused) ||
         page == Screen::ConfirmDelete || (page == Screen::Custom && extrasParent == Screen::Paused) ||
         ((page == Screen::Settings || page == Screen::Bindings || page == Screen::Replays || page == Screen::GameOptions ||
           page == Screen::PadLayout) &&
          returnPage == Screen::Paused) ||
         (page == Screen::Replays && returnPage == Screen::Game));
}
struct Region {
    int x, y, w, h;
    Hit type;
    int id, key;
};
vector<Region> regions;
Screen drawnPage = Screen::Title;

int heldControl = -1, layoutDrag = -1;
float grabX, grabY;
bool mousePending = false;
struct CursorPos { float x, y; };
CursorPos canvasPoint(HWND hwnd, LPARAM l) {
    RECT area{};
    GetClientRect(hwnd, &area);
    const auto dst = outputRect(area.right, area.bottom);
    if (!dst.w || !dst.h) return {-1, -1};
    const int iw = outputW ? outputW : dst.w, ih = outputH ? outputH : dst.h;
    const int canvas = originalAspect ? 540 : 640;
    double scale = min(double(iw) / canvas, ih / 360.);
    int w = max(1, int(canvas * scale + .5)), h = max(1, int(360 * scale + .5));
    float x = (short(LOWORD(l)) + .5f - dst.x) * iw / dst.w;
    float y = (area.bottom - short(HIWORD(l)) - .5f - dst.y) * ih / dst.h;
    return {320 - canvas / 2 + (x - (iw - w) / 2) * canvas / w, 360 - (y - (ih - h) / 2) * 360 / h};
}
const Region *hitTest(CursorPos pt) {
    const int margin = originalAspect ? 50 : 0;
    if (page != drawnPage || pt.x < margin || pt.x >= 640 - margin || pt.y < 0 || pt.y >= 360)
        return nullptr;
    for (auto it = regions.rbegin(); it != regions.rend(); ++it)
        if (pt.x >= it->x && pt.x < it->x + it->w && pt.y >= it->y && pt.y < it->y + it->h)
            return &*it;
    return nullptr;
}
void releasePointer(bool cancelDrag = true) {
    if (layoutDrag >= 0 && cancelDrag) {
        activePad()[layoutDrag] = beforeMove;
        movingPad = false;
    }
    heldControl = layoutDrag = -1;
    memset(mouseHeld, 0, sizeof mouseHeld);
    if (GetCapture() == window) ReleaseCapture();
}
void dragControl(CursorPos pt) {
    if (layoutDrag >= 0) {
        const int size = padSize[layoutDrag];
        auto &p = activePad()[layoutDrag];
        p.x = clamp(int(lround((pt.x - 116) / .85f - grabX)), 0, 480 - size);
        p.y = clamp(int(lround((pt.y - 37) / .85f - grabY)), 0, 320 - size);
    } else if (heldControl == 4) {
        const auto p = activePad()[4];
        float x = (pt.x - 50) / 1.125f - (p.x + 38);
        float y = pt.y / 1.125f - (p.y + 38);
        float limit = max(6.f, max(abs(x), abs(y)) * .414214f);
        mouseHeld[VK_LEFT] = x < -limit;
        mouseHeld[VK_RIGHT] = x > limit;
        mouseHeld[VK_UP] = y < -limit;
        mouseHeld[VK_DOWN] = y > limit;
    }
}
void focusRow(int id) {
    switch (page) {
    case Screen::Paused: pauseRow = id; break;
    case Screen::TitleMenu: titleRow = id; break;
    case Screen::GameOptions: optionRow = id; break;
    case Screen::Settings: setting = id; break;
    case Screen::Extras: extraRow = id; break;
    case Screen::Replays:
        if (replaySlot != id) feedback = 0;
        replaySlot = id;
        break;
    default: break;
    }
}
void mousePress(CursorPos pt) {
    auto hit = hitTest(pt);
    if (!hit || mousePending) return;
    int key = hit->key;
    const int id = hit->id;
    switch (hit->type) {
    case Hit::Game:
        if (firstGame != (id == 0)) pressed[VK_RIGHT] = true;
        break;
    case Hit::Row: focusRow(id); break;
    case Hit::Binding: bindRow = id % 16; bindPad = id >= 16; break;
    case Hit::Tab: setting = settingOrder[tabStart[id]]; break;
    case Hit::Hero:
        if (hero != id && !skeletonMode()) pressed[VK_RIGHT] = true;
        break;
    case Hit::Stage:
        if (id < stageLimit()) stage = id;
        break;
    case Hit::Upgrade: itemRow = id; break;
    case Hit::Confirm: confirmYes = id != 0; break;
    case Hit::Continue: views.yes = id != 0; break;
    case Hit::Layout: {
        if (layoutDrag >= 0) return;
        padIndex = layoutDrag = id;
        if (!movingPad) beforeMove = activePad()[id];
        movingPad = true;
        grabX = (pt.x - 116) / .85f - activePad()[id].x;
        grabY = (pt.y - 37) / .85f - activePad()[id].y;
        SetCapture(window);
        return;
    }
    case Hit::Pad: {
        if (!showTouch || state() != 2 || replaying) return;
        if (id == 3) {
            key = 'P';
            break;
        }
        heldControl = id;
        if (id == 4) {
            dragControl(pt);
            for (int k : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN})
                if (mouseHeld[k]) pressed[k] = true;
        } else {
            const int code = "XZC"[id];
            mouseHeld[code] = pressed[code] = true;
        }
        SetCapture(window);
        return;
    }
    case Hit::Key: break;
    }
    if (key) pressed[key] = true;
    mousePending = true;
}
void mouseWheel(int delta) {
    if (!delta || mousePending || page != drawnPage || layoutDrag >= 0) return;
    bool up = delta > 0;
    switch (page) {
    case Screen::Story: case Screen::End:
        scrollText = clamp(scrollText - delta * .4f, 0.f, storyScrollLimit(page == Screen::End));
        return;
    case Screen::Title: case Screen::Help: case Screen::Custom:
        pressed[up ? VK_LEFT : VK_RIGHT] = true;
        break;
    case Screen::Select: case Screen::Paused: case Screen::Settings: case Screen::Bindings: case Screen::GameOptions:
    case Screen::TitleMenu: case Screen::Extras: case Screen::Replays:
        pressed[up ? VK_UP : VK_DOWN] = true;
        break;
    default: break;
    }
}
void constrainWindow(RECT &r, int side, int borderX, int borderY) {
    // Black bars are part of the 16:9 client. Keep non-client chrome out of the ratio.
    int w = max(640, int(r.right - r.left) - borderX);
    int h = max(360, int(r.bottom - r.top) - borderY);
    const bool vertical = side == WMSZ_TOP || side == WMSZ_BOTTOM;
    const bool horizontal = side == WMSZ_LEFT || side == WMSZ_RIGHT;
    int units = vertical ? (h + 4) / 9 : horizontal ? (w + 8) / 16 : (16 * w + 9 * h + 168) / 337;
    w = units * 16 + borderX;
    h = units * 9 + borderY;
    if (side == WMSZ_LEFT || side == WMSZ_TOPLEFT || side == WMSZ_BOTTOMLEFT)
        r.left = r.right - w;
    else r.right = r.left + w;
    if (side == WMSZ_TOP || side == WMSZ_TOPLEFT || side == WMSZ_TOPRIGHT)
        r.top = r.bottom - h;
    else r.bottom = r.top + h;
}
LRESULT CALLBACK events(HWND hwnd, UINT m, WPARAM k, LPARAM l) {
    switch (m) {
    case WM_SIZING:
        if (!fullscreen && !IsZoomed(hwnd)) {
            RECT outer{}, client{};
            GetWindowRect(hwnd, &outer);
            GetClientRect(hwnd, &client);
            constrainWindow(*reinterpret_cast<RECT *>(l), int(k),
                            outer.right - outer.left - client.right, outer.bottom - outer.top - client.bottom);
            return TRUE;
        }
        break;
    case WM_GETMINMAXINFO:
        if (!fullscreen) {
            RECT minSize{0, 0, 640, 360};
            AdjustWindowRect(&minSize, WS_OVERLAPPEDWINDOW, FALSE);
            reinterpret_cast<MINMAXINFO *>(l)->ptMinTrackSize =
                {minSize.right - minSize.left, minSize.bottom - minSize.top};
            return 0;
        }
        break;
    case WM_SYSKEYDOWN:
        if (k == VK_F10 && !(l & (1u << 29))) {
            if (!(l & (1u << 30))) pressInput(VK_F10, false);
            held[VK_F10] = true;
            return 0;
        }
        if (k == VK_RETURN && (l & (1u << 29))) {
            if (!(l & (1u << 30))) pressed[VK_F11] = true;
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (k == VK_RETURN) return 0;
        break;
    case WM_SYSKEYUP:
        if (k == VK_F10) {
            held[VK_F10] = false;
            return 0;
        }
        if (k == VK_RETURN) {
            held[VK_RETURN] = false;
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        const auto pt = canvasPoint(hwnd, l);
        const auto hit = hitTest(pt);
        if (heldControl >= 0 || layoutDrag >= 0)
            dragControl(pt);
        else if (!mousePending && page != Screen::Replays && hit && hit->type == Hit::Row)
            focusRow(hit->id);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            POINT pos{};
            GetCursorPos(&pos);
            ScreenToClient(hwnd, &pos);
            const bool over = hitTest(canvasPoint(hwnd, MAKELPARAM(pos.x, pos.y))) != nullptr;
            SetCursor(LoadCursor(nullptr, over ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN:
        if (!capturing && (focused || test)) mousePress(canvasPoint(hwnd, l));
        return 0;
    case WM_LBUTTONUP:
        if (layoutDrag >= 0) {
            dragControl(canvasPoint(hwnd, l));
            releasePointer(false);
            movingPad = false;
            if (returnPage == Screen::Paused) applyPadLayout();
            savePrefs();
        } else if (heldControl >= 0)
            releasePointer();
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        releasePointer();
        break;
    case WM_MOUSEWHEEL:
        if (!capturing) mouseWheel(GET_WHEEL_DELTA_WPARAM(k));
        return 0;
    case WM_RBUTTONDOWN:
        if (capturing) { pendingBind = -1; return 0; }
        if (layoutDrag >= 0) releasePointer();
        else if (!mousePending && page != Screen::Title && (page != Screen::Game || replaying)) {
            pressed[VK_ESCAPE] = true;
            mousePending = true;
        }
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_MOVE:
        if (window)
            readMonitor();
        break;
    case WM_CLOSE:
        quit = true;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_KILLFOCUS:
        capturing = false;
        pendingBind = 0;
        focused = false;
        releasePointer();
        mousePending = false;
        rumbleController(0);
        memset(held, 0, sizeof(held));
        memset(pressed, 0, sizeof(pressed));
        if (page == Screen::Game && !replaying) {
            pauseRow = 0;
            page = Screen::Paused;
        }
        volume();
        return 0;
    case WM_SETFOCUS:
        focused = true;
        volume();
        return 0;
    case WM_KEYDOWN:
        if (k < 256) {
            if (!(l & (1u << 30)))
                pressInput(int(k), false);
            held[k] = true;
        }
        return 0;
    case WM_KEYUP:
        if (k < 256)
            held[k] = false;
        return 0;
    }
    return DefWindowProcW(hwnd, m, k, l);
}
void openWindow() {
    SetProcessDPIAware();
    WNDCLASSW wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = events;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"GoldKnights";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    DWORD style = test ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    int zoom = (test || GetSystemMetrics(SM_CYSCREEN) < 900) ? 60 : 80;
    RECT rc{0, 0, 16 * zoom, 9 * zoom};
    AdjustWindowRect(&rc, style, FALSE);
    window = CreateWindowW(wc.lpszClassName, L"Knight in Pants  |  Gold Knights I + II", style,
                           test ? 0 : CW_USEDEFAULT, 0, rc.right - rc.left, rc.bottom - rc.top, nullptr,
                           nullptr, wc.hInstance, nullptr);
    dc = GetDC(window);
    PIXELFORMATDESCRIPTOR pf{};
    pf.nSize = sizeof(pf);
    pf.nVersion = 1;
    pf.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pf.iPixelType = PFD_TYPE_RGBA;
    pf.cColorBits = 32;
    pf.cDepthBits = 24;
    if (!dc || !SetPixelFormat(dc, ChoosePixelFormat(dc, &pf), &pf) ||
        !wglMakeCurrent(dc, wglCreateContext(dc)))
        fail(0);
    readMonitor();
    swapInterval = (Interval)wglGetProcAddress("wglSwapIntervalEXT");
    if (uintptr_t(swapInterval) <= 3 || uintptr_t(swapInterval) == ~uintptr_t(0))
        swapInterval = nullptr;
    if (test)
        applySync();
    else {
        bool full = readPrefs();
        initControllers(window);
        ShowWindow(window, SW_SHOW);
        if (full)
            toggle();
        applySync();
        volume();
    }
}
void begin() {
    const bool fromSelection = page == Screen::Select || page == Screen::ConfirmNew;
    stage = clamp(stage, 0, stageLimit() - 1);
    if (skeletonMode())
        hero = 0;
    page = Screen::Game;
    music(0);
    volume();
    start(stage, hero, fromSelection);
}
static void resumeGameMenuMusic(bool selecting) {
    if (firstGame)
        firstMusic(selecting ? "makai_13_16bit_44k" : "makai_01_16bit_44k", selecting);
    else
        music(selecting ? 13 : 100, selecting);
}

void step() {
    mousePending = false;
    if (capturing) {
        if (pendingBind) {
            if (pendingBind > 0 && bindings.assign(bindRow, bindPad, pendingBind)) savePrefs();
            pendingBind = 0;
            capturing = false;
        }
        memset(pressed, 0, sizeof pressed);
        return;
    }
    if (heldControl >= 0 && (page != Screen::Game || !showTouch || state() != 2 || replaying))
        releasePointer();
    poll();
    // The same button confirms a hero and advances the world map.
    // Only a new press while already on the map should skip it.
    const bool skipMap = page == Screen::Game && state() == 0 && (pressed['Z'] || pressed[VK_SPACE]);
    if (pressed[VK_F11]) {
        toggle();
        applySync();
        savePrefs();
    }
    if (pressed['M']) {
        muted = !muted;
        volume();
        savePrefs();
    }
    bool ok = pressed[VK_RETURN] || pressed['Z'] || pressed[VK_SPACE];
    bool back = pressed[VK_ESCAPE] || pressed[ControllerBack];
    bool left = pressed[VK_LEFT] || pressed['A'] || pressed[VK_PRIOR],
         right = pressed[VK_RIGHT] || pressed['D'] || pressed[VK_NEXT];
    bool up = pressed[VK_UP] || pressed['W'], down = pressed[VK_DOWN] || pressed['S'];
    const Screen beforeMenu = page;
    auto cue = [](bool confirm = false) {
        if (!muted && (focused || test))
            selectionSound(confirm);
    };
    const bool paused = page == Screen::Paused;
    const bool atTitle = page == Screen::TitleMenu;
    const bool resumeKey = paused && (pressed[VK_ESCAPE] || pressed['P'] ||
                                      (pressed[VK_RETURN] && padState[VK_RETURN]));
    auto selected = Action::Play;
    bool activate = false;
    if (paused || atTitle) {
        auto rows = menuActions(page);
        int &row = paused ? pauseRow : titleRow;
        if (up != down) {
            row = (row + (up ? -1 : 1) + rows.count) % rows.count;
            cue();
        }
        selected = rows.items[row];
        activate = ok && !back && !resumeKey;
    }
    auto choose = [&](Action a) { return activate && selected == a; };
    if ((pressed[VK_TAB] || choose(Action::Settings)) && pcOptionsOn(page)) {
        returnPage = page;
        page = Screen::Settings;
        releasePointer();
        setting = 0;
        memset(pressed, 0, sizeof(pressed));
        volume();
        return;
    }
    bool gameMenu = pressed['O'] || pressed[VK_NEXT] || choose(Action::Options);
    if (gameMenu && (page == Screen::Paused || page == Screen::TitleMenu)) {
        returnPage = page;
        page = Screen::GameOptions;
        optionRow = 0;
        memset(pressed, 0, sizeof pressed);
        volume();
        cue(true);
        return;
    }
    switch (page) {
    case Screen::GameOptions: {
        const int rows = 5;
        if (back || gameMenu) {
            page = returnPage;
            break;
        }
        if (up != down) {
            optionRow = (optionRow + rows + (up ? -1 : 1)) % rows;
            cue();
        }
        if (optionRow == 4) {
            if (ok) {
                page = Screen::PadLayout;
                padIndex = 0;
                movingPad = false;
            }
            break;
        }
        if (!ok && left == right)
            break;
        const int dir = left ? -1 : 1;
        if (optionRow >= 2)
            cue(ok);
        auto &opts = activeOptions();
        if (optionRow < 2) {
            int &level = optionRow == 0 ? opts.music : opts.effects;
            level = (level + dir + 4) % 4;
            setGameVolume(opts.music, opts.effects);
            cue(ok);
        } else if (optionRow == 2) {
            opts.vibration = !opts.vibration;
            if (!test)
                rumbleController(opts.vibration ? 160 : 0);
        } else {
            // Japanese overrides the first game's menus and artwork. Preserve
            // the five-language preference used by PC settings and game II.
            const int count = firstGame ? 6 : 3;
            int current = japaneseGameI() ? 5 : language < count ? language : 1;
            int next = (current + count + dir) % count;
            if (firstGame)
                japaneseI = next == 5;
            if (next != 5)
                language = next;
        }
        if (returnPage == Screen::Paused) {
            M(game + (firstGame ? 0xf0 : 0x178)) = opts.music;
            M(game + (firstGame ? 0xf4 : 0x17c)) = opts.effects;
            M(game + (firstGame ? 0x20 : 0x9c)) = gameLanguage();
        }
        savePrefs();
        break;
    }
    case Screen::PadLayout: {
        if (layoutDrag >= 0) {
            if (back) releasePointer();
            break;
        }
        if (movingPad) {
            auto &pos = activePad()[padIndex];
            if (back || ok) {
                if (back)
                    pos = beforeMove;
                movingPad = false;
                if (back)
                    break;
            } else {
                pos.x = clamp(pos.x + 4 * (keys[VK_RIGHT] - keys[VK_LEFT]), 0, 480 - padSize[padIndex]);
                pos.y = clamp(pos.y + 4 * (keys[VK_DOWN] - keys[VK_UP]), 0, 320 - padSize[padIndex]);
                break;
            }
        } else if (back) {
            page = Screen::GameOptions;
            break;
        } else if (pressed['C']) {
            activePad() = firstGame ? defaultPadI : defaultPad;
        } else if (pressed['X']) {
            showTouch = !showTouch;
            savePrefs();
            break;
        } else {
            if (up || left)
                padIndex = (padIndex + 4) % 5;
            else if (down || right)
                padIndex = (padIndex + 1) % 5;
            if (ok) {
                beforeMove = activePad()[padIndex];
                movingPad = true;
            }
            break;
        }
        if (returnPage == Screen::Paused)
            applyPadLayout();
        savePrefs();
        break;
    }
    case Screen::Bindings: {
        const int reset = int(bindings.keyboard.size());
        if (back || pressed[VK_TAB]) {
            page = Screen::Settings;
            break;
        }
        if (up != down) {
            do {
                bindRow = (bindRow + (up ? reset : 1)) % (reset + 1);
            } while (bindPad && bindRow >= int(bindings.pad.size()) && bindRow != reset);
            cue();
        }
        if (left != right && bindRow < int(bindings.pad.size())) {
            bindPad = !bindPad;
            cue();
        }
        if (ok) {
            if (bindRow == reset) {
                bindings = {};
                savePrefs();
            } else {
                capturing = true;
                pendingBind = 0;
            }
            cue(true);
        }
        break;
    }
    case Screen::Settings: {
        const bool prevTab = pressed['Q'] || pressed[VK_PRIOR];
        const bool nextTab = pressed['E'] || pressed[VK_NEXT];
        if (prevTab || nextTab) {
            if (prevTab != nextTab) {
                int tab = (settingsTab(setting) + (prevTab ? 2 : 1)) % 3;
                setting = settingOrder[tabStart[tab]];
                cue();
            }
            break;
        }
        if (up != down) {
            constexpr int count = size(settingOrder);
            int i = find(std::begin(settingOrder), end(settingOrder), setting) - std::begin(settingOrder);
            do {
                i = (i + (up ? -1 : 1) + count) % count;
            } while (!visibleSetting(settingOrder[i]));
            setting = settingOrder[i];
            cue();
        }
        if (back || pressed[VK_TAB]) {
            page = returnPage;
            savePrefs();
            break;
        }
        if (ok || left || right) {
            int dir = left ? -1 : 1;
            switch (setting) {
            case 0:
                language = (language + dir + 5) % 5;
                break;
            case 1:
                toggle();
                applySync();
                break;
            case 2:
                vsync = !vsync;
                if (vsync)
                    cadence = 0;
                applySync();
                break;
            case 3:
                cadence = (cadence + dir + 4) % 4;
                if (cadence) {
                    vsync = false;
                    applySync();
                }
                break;
            case 4:
                limitedFX = !limitedFX;
                break;
            case 5:
                muted = !muted;
                break;
            case 6:
                resolution = (resolution + dir + 5) % 5;
                if (resolution == nativeResolution) originalAspect = true;
                break;
            case 7:
                originalAspect = !originalAspect;
                break;
            case 8:
                showTouch = !showTouch;
                break;
            case 9:
                japaneseI = !japaneseI;
                break;
            case 11:
                page = Screen::Bindings;
                bindRow = 0;
                bindPad = controls != Controls::Keyboard;
                break;
            case 12:
                integerScale = !integerScale;
                break;
            case 10: {
                constexpr int albums = int(Soundtrack::Count);
                int next = int(soundtrack());
                do { next = (next + dir + albums) % albums; } while (!albumInstalled(Soundtrack(next)));
                setSoundtrack(Soundtrack(next));
                break;
            }
            }
            savePrefs();
        }
        break;
    }
    case Screen::Story:
        if (back || ok || pressed['I'] || pressed['C'])
            page = returnPage;
        if (keys[VK_UP])
            scrollText = max(0.f, scrollText - 10.f);
        if (keys[VK_DOWN])
            scrollText = min(storyScrollLimit(page == Screen::End), scrollText + 10.f);
        break;
    case Screen::Title:
        if ((left || right) && hasGame(!firstGame)) {
            firstGame = !firstGame;
            setGameVolume(activeOptions().music, activeOptions().effects);
            mode = firstGame ? 0 : preferredModeII;
            upgrades = weaponChoices = 0;
            extraRow = itemRow = 0;
            gameSelectorSound();
            savePrefs();
            stage = 0;
            hero = 0;
        }
        if (back)
            quit = true;
        else if (ok) {
            page = Screen::Logo;
            logoTicks = 0;
            gameSelectorSound(true);
        }
        break;
    case Screen::Logo:
        if (back)
            page = Screen::Title;
        else if (++logoTicks >= 40 || ok) {
            music(0); // Restart the theme in sync even if the collection used the same song.
            startTitle(true);
            skipOpening = false;
            page = Screen::Opening;
        }
        break;
    case Screen::Opening:
        skipOpening |= ok || back || pressed['P'];
        break;
    case Screen::OriginalTitle:
        if (back) {
            page = Screen::Title;
            music(100);
        } else if (ok) {
            titleRow = 0;
            page = Screen::TitleMenu;
        }
        break;
    case Screen::TitleMenu:
        if (back)
            page = Screen::OriginalTitle;
        else if (choose(Action::Play))
            page = Screen::Select;
        else if (pressed['X'] || choose(Action::Extras)) {
            extrasParent = page;
            page = Screen::Extras;
            feedback = 0;
        } else if (pressed['C'] || pressed['I'] || choose(Action::Story)) {
            returnPage = page;
            page = Screen::Story;
            scrollText = 0;
        }
        break;
    case Screen::Extras: {
        int rows = firstGame ? 5 : 6;
        if (up != down)
            extraRow = (extraRow + (up ? -1 : 1) + rows) % rows;
        if (back) {
            rememberCampaignMode();
            page = extrasParent;
            break;
        }
        if (extraRow == 0 && (left || right || ok)) {
            if (left && right)
                break;
            cycleMode(left ? -1 : 1);
            stage = 0;
        } else if (ok) {
            returnPage = page;
            feedback = 0;
            if (extraRow == 1)
                page = Screen::Custom;
            if (extraRow == 2) {
                rankByTime = false;
                page = Screen::Records;
            }
            if (!firstGame && extraRow == 3)
                page = Screen::Replays;
            if (extraRow == rows - 2) {
                page = Screen::Help;
                helpPage = 0;
            }
            if (extraRow == rows - 1)
                page = Screen::Services;
        }
        break;
    }
    case Screen::Custom: {
        int count = firstGame ? 6 : 8;
        if (left || up)
            itemRow = (itemRow + count - 1) % count;
        if (right || down)
            itemRow = (itemRow + 1) % count;
        if (extrasParent != Screen::Paused && ok && upgradeMenu().allows(itemRow, hero)) {
            const U before = upgrades;
            if (itemRow == 1 || itemRow == 2) {
                weaponChoices ^= 1u << itemRow;
                selectHero(hero);
            } else {
                upgrades ^= 1u << itemRow;
            }
            if (before != upgrades)
                stage = 0;
        }
        if (back)
            page = extrasParent == Screen::Paused ? Screen::Paused : Screen::Extras;
        break;
    }
    case Screen::Help: {
        const int count = helpCount();
        if (back)
            page = returnPage;
        else if (pressed[VK_PRIOR] || pressed[VK_NEXT] || pressed['Q'] || pressed['E']) {
            helpPage = adjacentHelpSection(helpPage, pressed[VK_PRIOR] || pressed['Q'] ? -1 : 1);
        } else if (left || up)
            helpPage = (helpPage + count - 1) % count;
        else if (right || down || ok)
            helpPage = (helpPage + 1) % count;
        break;
    }
    case Screen::Services:
        if (ok || back)
            page = Screen::Extras;
        break;
    case Screen::ConfirmDelete:
        if (back || ok) {
            feedback = !back && confirmYes ? (deleteReplay(replaySlot) ? 3 : -1) : 0;
            confirmYes = false;
            page = Screen::Replays;
        } else if (left || right || up || down)
            confirmYes = !confirmYes;
        break;
    case Screen::Replays:
        if (up || down) {
            replaySlot = (replaySlot + (up ? replaySlots - 1 : 1)) % replaySlots;
            feedback = 0;
        }
        if (back) {
            page = returnPage;
            if (page == Screen::Records)
                returnPage = Screen::Select;
            feedback = 0;
        } else if ((pressed[VK_DELETE] || pressed['C']) && replayExists(replaySlot)) {
            confirmYes = false;
            feedback = 0;
            page = Screen::ConfirmDelete;
        } else if (ok) {
            if (returnPage == Screen::Paused || returnPage == Screen::Records || returnPage == Screen::Game) {
                if (replayExists(replaySlot) && feedback != 2)
                    feedback = 2;
                else
                    feedback = saveReplay(replaySlot) ? 1 : -1;
            } else if (loadReplay(replaySlot, stage, hero)) {
                page = Screen::Game;
                feedback = 0;
            } else
                feedback = -1;
        }
        break;
    case Screen::Select: {
        const bool previous = pressed['Q'] || pressed[VK_PRIOR];
        const bool next = pressed['E'] || pressed[VK_NEXT];
        if (previous || next) {
            if (previous != next) {
                cycleMode(next ? 1 : -1);
                stage = min(stage, stageLimit() - 1);
                rememberCampaignMode();
                cue();
            }
            break;
        }
        if (pressed['X']) {
            extrasParent = page;
            page = Screen::Extras;
            feedback = 0;
            break;
        }
        if ((left || right) && !skeletonMode()) {
            selectHero(hero ^ 1);
            cue();
        }
        if (stageLimit() > 1 && up != down) {
            stage = (stage + (down ? 1 : -1) + stageLimit()) % stageLimit();
            cue();
        }
        if (back)
            page = Screen::TitleMenu;
        else if (stageLimit() > 1 && (pressed['N'] || (padState['C'] && pressed['C']))) {
            confirmYes = resetFailed = false;
            page = Screen::ConfirmNew;
        } else if (ok)
            begin();
        break;
    }
    case Screen::ConfirmNew:
        if (back || (ok && !confirmYes))
            page = Screen::Select;
        else if (ok) {
            if (resetStageLimit()) {
                stage = 0;
                begin();
            } else {
                resetFailed = true;
                confirmYes = false;
            }
        } else if (left || right || up || down)
            confirmYes = !confirmYes;
        break;
    case Screen::Game:
        if (!focused && !test) {
            memset(pressed, 0, sizeof pressed);
            return;
        }
        if (replaying) {
            if (back || pressed[VK_RETURN] || pressed['P']) {
                stopReplay(stage, hero);
                page = Screen::Replays;
                returnPage = Screen::Extras;
                resumeGameMenuMusic(extrasParent == Screen::Select);
            }
        } else if (!firstGame && views.replayButton && pressed['X']) {
            returnPage = page;
            page = Screen::Replays;
            feedback = 0;
        } else if (state() == 4) {
            if (continuePrompt()) {
                if (left || right || up || down)
                    views.yes = !views.yes;
                if (ok || back)
                    views.decision = back || !views.yes ? 2 : 1;
            }
        } else if (isIntro() && (pressed['Z'] || pressed[VK_SPACE])) {
            if (firstGame)
                B(game + 0x34) = 1;
            else
                B(game + 0xb0) = 1;
        } else if (pressed[VK_ESCAPE] || pressed['P'] || pressed[VK_RETURN]) {
            pauseRow = 0;
            page = Screen::Paused;
        }
        break;
    case Screen::Paused:
        if (resumeKey || choose(Action::Resume)) {
            page = Screen::Game;
            // Do not turn the menu confirmation into a jump.
            keys['Z'] = false;
        } else if (!firstGame && (pressed['U'] || pressed[VK_PRIOR] || choose(Action::Upgrades))) {
            extrasParent = page;
            page = Screen::Custom;
        } else if (!firstGame && (pressed['X'] || choose(Action::SaveReplay))) {
            returnPage = page;
            page = Screen::Replays;
            feedback = 0;
        } else if (pressed['C'] || pressed['H'] || choose(Action::Help)) {
            returnPage = page;
            page = Screen::Help;
            helpPage = helpCount() - 1;
        } else if (pressed['Q'] || pressed[ControllerBack] || choose(Action::Exit)) {
            confirmYes = false;
            page = Screen::ConfirmExit;
        } else if (choose(Action::Retry)) {
            confirmYes = false;
            page = Screen::ConfirmRetry;
        } else if (pressed['R'] && state() == 2)
            begin();
        break;
    case Screen::ConfirmRetry:
        if (back || (ok && !confirmYes))
            page = Screen::Paused;
        else if (ok)
            begin();
        else if (left || right || up || down)
            confirmYes = !confirmYes;
        break;
    case Screen::ConfirmExit:
        if (back || (ok && !confirmYes))
            page = Screen::Paused;
        else if (ok) {
            page = Screen::OriginalTitle;
        } else if (left || right || up || down)
            confirmYes = !confirmYes;
        break;
    case Screen::Records:
        if (firstGame && (left || right || pressed['X'])) {
            rankByTime = !rankByTime;
        } else if (!firstGame && returnPage == Screen::Select && pressed['X']) {
            returnPage = Screen::Records;
            page = Screen::Replays;
            feedback = 0;
        } else if (back || ok) {
            page = returnPage;
            feedback = 0;
        }
        break;
    default:
        break;
    }
    if (page != Screen::Game && heldControl >= 0)
        releasePointer();
    if (beforeMenu != page && beforeMenu != Screen::Title && beforeMenu != Screen::Logo &&
        beforeMenu != Screen::Opening && (beforeMenu != Screen::Game || page == Screen::Replays))
        cue(!back);
    else if (beforeMenu == page) {
        const bool direction = left || right || up || down;
        if ((page == Screen::Extras && (direction || ok)) ||
            (page == Screen::Replays && (up || down || ok)) ||
            (page == Screen::Records && firstGame && (left || right || pressed['X'])) ||
            (page == Screen::Help && (direction || ok || pressed['Q'] || pressed['E'])) ||
            (page == Screen::Custom && (direction || (ok && !upgradeMenu().readOnly))) ||
            ((page == Screen::ConfirmExit || page == Screen::ConfirmNew || page == Screen::ConfirmRetry || page == Screen::ConfirmDelete) && direction) ||
            (page == Screen::Game && !replaying && state() == 4 && continuePrompt() && (direction || ok)))
            cue(ok);
    }
    if (page == Screen::TitleMenu && beforeMenu == Screen::Select)
        titleRow = 0;
    if (page == Screen::Select && beforeMenu == Screen::TitleMenu)
        resumeGameMenuMusic(true);
    if (page == Screen::Opening || page == Screen::OriginalTitle || page == Screen::TitleMenu) {
        if (!titleLoaded())
            startTitle(false);
        if (beforeMenu == Screen::Select || beforeMenu == Screen::ConfirmExit)
            resumeGameMenuMusic(false);
        // Keep an early tap through the initial fade. Never pass it to the menu.
        const bool skip = skipOpening && !views.direction;
        if (skip)
            skipOpening = false;
        if (tickTitle(skip) && page == Screen::Opening) {
            skipOpening = false;
            page = Screen::OriginalTitle;
        }
    }
    if (page == Screen::Game) {
        if (!firstGame && !replaying && state() == 2 && (upgrades & 128u) && mode != 3 && left != right)
            if (pressed[VK_PRIOR] || pressed[VK_NEXT])
                M(play + 0x3c) = pressed[VK_PRIOR] ? -1 : 1;
        U res = tick(skipMap);
        stage = stageNumber();
        if (res != 3 || replayDone()) {
            if (replaying) {
                stopReplay(stage, hero);
                page = Screen::Replays;
                returnPage = Screen::Extras;
            } else {
                returnPage = Screen::Select;
                rankByTime = false;
                page = Screen::Records;
            }
            resumeGameMenuMusic(page == Screen::Records || extrasParent == Screen::Select);
        }
    }
    memset(pressed, 0, sizeof pressed);
    volume();
}
void drawPage(float alpha) {
    regions.clear();
    drawnPage = page;
    if (page == Screen::Logo || page == Screen::Opening || page == Screen::OriginalTitle)
        hotspot(0, 0, 640, 360, 'Z');
    if (page == Screen::Game && !replaying) {
        if (isIntro() || state() == 0)
            hotspot(0, 0, 640, 360, 'Z');
        else if (showTouch && state() == 2) {
            for (int i = 0; i < 5; ++i) {
                if (!(touchMask() & (1u << i))) continue;
                auto p = activePad()[i];
                int n = int(ceil(padSize[i] * 1.125f));
                region(50 + int(p.x * 1.125f), int(p.y * 1.125f), n, n, Hit::Pad, i);
            }
        }
    }
    if (page == Screen::Opening || page == Screen::OriginalTitle || page == Screen::TitleMenu) {
        presentFrame(alpha);
        menu(page, stage, hero, muted, controls, alpha);
    } else if (page != Screen::Game)
        menu(page, stage, hero, muted, controls);
    else if (state() == 0) {
        if (firstGame)
            presentFrame(alpha);
        menu(Screen::Map, stage, hero, muted, controls, alpha);
    } else
        presentFrame(alpha);
    if (page == Screen::Game &&
        ((showTouch && isIntro()) || state() == 4 || state() == 5 ||
         views.credits >= 0 || views.background >= 0 || views.lancelot >= 0 ||
         views.fade || previousViews.fade || replaying))
        menu(Screen::Overlay, stage, hero, muted, controls, alpha);
}
void capture() {
    RECT area;
    GetClientRect(window, &area);
    int w = area.right, h = area.bottom;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    vector<unsigned char> data(w * h * 3);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, data.data());
    FILE *fp = fopen("screen.ppm", "wb");
    if (!fp)
        fail(0);
    fprintf(fp, "P6\n%d %d\n255\n", w, h);
    for (int i = h - 1; i >= 0; i--)
        fwrite(data.data() + i * w * 3, 1, w * 3, fp);
    fclose(fp);
}
int check(int argc, char **argv) {
    firstGame = argc > 5 && atoi(argv[5]) == 1;
    int count = argc > 2 ? atoi(argv[2]) : 180;
    stage = argc > 3 ? atoi(argv[3]) : 0;
    hero = argc > 4 ? atoi(argv[4]) : 0;
    if (stage < 0 || stage > 5 || hero < 0 || hero > 1)
        return 2;
    if (count == -61 && argc >= 8) {
        // Stage 1, Arthur. Collect the 200-point treasure while scrolling.
        mode = firstGame ? 2 : 0;
        upgrades = 11;
        const int jump = firstGame ? 380 : 310;
        const int pickup = firstGame ? 405 : 314;
        const int elapsed = clamp(atoi(argv[6]), 0, 25);
        start(0, 0);
        U prior = 0;
        for (int i = 0; i <= pickup + elapsed; ++i) {
            keys[VK_RIGHT] = i > 40;
            keys['X'] = i >= 50 && i % 4 != 0;
            keys['Z'] = i == jump || i == jump + 7;
            if (i == pickup) prior = scoreNow();
            if (tick() != 3 || (i == pickup && scoreNow() != prior + 200)) return 118;
        }
        resolution = argc > 8 ? clamp(atoi(argv[8]), 0, nativeResolution) : 0;
        originalAspect = resolution == nativeResolution;
        integerScale = argc > 9 && atoi(argv[9]);
        const int width = argc > 10 ? clamp(atoi(argv[10]), 640, 3840) : 960;
        SetWindowPos(window, nullptr, 0, 0, width, width * 9 / 16, SWP_NOZORDER);
        output();
        presentFrame(clamp(atoi(argv[7]), 0, 1000) / 1000.f);
        endOutput();
        capture();
        return glGetError() != 0;
    }
    if (count == -60) {
        const int view = argc > 6 ? atoi(argv[6]) : 0;
        language = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 1;
        auto press = [](int code, bool pad = false) { pressInput(code, pad); step(); };
        press(VK_TAB);
        press(VK_DOWN);
        if (hasGame(true)) press(VK_DOWN);
        press(VK_DOWN);
        press(VK_RETURN);
        if (page != Screen::Bindings || bindRow || bindPad) return 101;
        press(VK_RETURN);
        press('M');
        if (!capturing) return 102;
        press('X');
        if (capturing || bindings.keyboard[0] != 'X' || bindings.keyboard[1] != 'Z') return 103;
        press(VK_RIGHT);
        press('Z', true);
        drawPage(1);
        press(ControllerBack, true);
        if (bindings.pad[0] != ControllerBack || capturing) return 104;
        press(VK_RETURN);
        press(VK_TAB, true);
        if (capturing || page != Screen::Bindings) return 105;
        if (!view) {
            drawPage(1);
            capture();
            press(VK_UP);
            press(VK_RETURN);
            return bindings.keyboard == Bindings{}.keyboard && bindings.pad == Bindings{}.pad ? 0 : 106;
        }
        press(ControllerBack, true);
        press('E');
        press(VK_DOWN);
        press(VK_LEFT);
        press(VK_DOWN);
        press(VK_DOWN);
        press(VK_RIGHT);
        if (!integerScale || resolution != nativeResolution || !originalAspect) return 107;
        FILE *prefs = tmpfile();
        if (!prefs) return 108;
        writeSettings(prefs);
        rewind(prefs);
        bindings = {};
        integerScale = false;
        resolution = 0;
        readSettings(prefs);
        fclose(prefs);
        if (!integerScale || resolution != nativeResolution || bindings.keyboard[0] != 'X' ||
            bindings.pad[0] != ControllerBack) return 109;
        output();
        auto dst = outputRect(1920, 1080);
        if (outputW != 480 || outputH != 320 || dst.w != 1440 || dst.h != 960 || dst.x != 240 || dst.y != 60)
            return 110;
        auto small = outputRect(360, 200);
        if (small.w != 300 || small.h != 200) return 111;
        drawPage(1);
        endOutput();
        if (hitTest(canvasPoint(window, MAKELPARAM(210, 286)))) return 112;
        auto hit = hitTest(canvasPoint(window, MAKELPARAM(480, 286)));
        if (!hit || hit->type != Hit::Row || hit->id != 12) return 113;
        if (view == 1) {
            capture();
            return 0;
        }
        press(VK_ESCAPE);
        start(stage, hero);
        page = Screen::Game;
        for (int i = 0; i < 50; ++i) step();
        held['X'] = true;
        press('X');
        if (!keys['Z'] || keys['X']) return 114;
        held['X'] = false;
        padState[ControllerBack] = true;
        press(ControllerBack, true);
        if (!keys['Z'] || page != Screen::Game) return 115;
        padState[ControllerBack] = false;
        press(VK_ESCAPE);
        if (page != Screen::Paused) return 116;
        press(VK_ESCAPE);
        if (view == 3) originalAspect = false;
        if (view == 4)
            SetWindowPos(window, nullptr, 0, 0, 1920, 1080, SWP_NOZORDER);
        output();
        drawPage(1);
        endOutput();
        capture();
        return glGetError() || outputW != (originalAspect ? 480 : 569) ? 117 : 0;
    }
    if (count == -48 && !firstGame) {
        ReplayInfo meta{};
        const int slot = replaySlots - 1;
        if (!replayInfo(slot, meta) || !loadReplay(slot, stage, hero))
            return 212;
        fprintf(stderr, "replay date %s\n", meta.date);
        stopReplay(stage, hero);
        replaySlot = slot;
        menu(Screen::Replays, stage, hero, false);
        capture();
        return glGetError() != 0;
    }
    if (count == -47 && !firstGame) {
        // Render drawConfig in a separate build process. Never replace a live level.
        originalAspect = true;
        showTouch = false;
        start(9, 0, false);
        for (int i = 0; i < 90; ++i)
            tick();
        if (rawStage() != 9 || state() != 12)
            return 201;
        presentFrame(1);
        RECT area{};
        GetClientRect(window, &area);
        int h = min(int(area.bottom), int(area.right) * 2 / 3), w = h * 3 / 2;
        if (!w || !h || w > 2048 || h > 2048)
            return 202;
        vector<U> pixels(w * h);
        glReadPixels((area.right - w) / 2, (area.bottom - h) / 2, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        if (glGetError())
            return 203;
        for (auto &pixel : pixels)
            pixel |= 0xff000000;
        FILE *file = fopen("data/pad-preview.rgba", "wb");
        if (!file)
            return 204;
        int dims[]{w, h};
        bool valid = fwrite(dims, sizeof dims, 1, file) == 1;
        for (int i = h - 1; valid && i >= 0; --i)
            valid = fwrite(&pixels[i * w], sizeof(U), w, file) == size_t(w);
        return fclose(file) || !valid ? 205 : 0;
    }
    auto reachTitle = []() {
        for (auto expected : {Screen::Logo, Screen::Opening}) {
            pressed[VK_RETURN] = true;
            step();
            if (page != expected)
                fail(0x35e3c);
        }
        pressed['Z'] = true;
        for (int i = 0; i < 80 && (page == Screen::Opening || views.direction); ++i)
            step();
        if (page != Screen::OriginalTitle || views.direction)
            fail(0x27bc0);
    };
    auto openTitleMenu = [&]() {
        reachTitle();
        pressed[VK_RETURN] = true;
        step();
        if (page != Screen::TitleMenu || titleRow)
            fail(0x27bc0);
    };
    auto openTitle = [&]() {
        openTitleMenu();
        pressed[VK_RETURN] = true;
        step();
        if (page != Screen::Select)
            fail(0x35e3c);
    };
    auto finishIntro = []() {
        if (page != Screen::Game || !isIntro())
            return;
        for (int i = 0; i < 1300 && isIntro(); ++i)
            step();
        if (state() != 0)
            fail(0x30df2);
    };
    if (count == -51 && hasGame(firstGame)) {
        const int chosen = hero;
        originalAspect = argc > 6 && atoi(argv[6]);
        controls = Controls(argc > 7 ? clamp(atoi(argv[7]), 0, 3) : 0);
        language = argc > 8 ? clamp(atoi(argv[8]), 0, 4) : 1;
        auto event = [](UINT msg, int x, int y) {
            SendMessageW(window, msg, 0, MAKELPARAM(x * 3 / 2, y * 3 / 2));
        };
        auto click = [&](int x, int y) {
            drawPage(1);
            event(WM_MOUSEMOVE, x, y);
            event(WM_LBUTTONDOWN, x, y);
            event(WM_LBUTTONUP, x, y);
            step();
        };
        auto back = []() {
            SendMessageW(window, WM_RBUTTONDOWN, 0, 0);
            step();
        };
        auto pc = [&]() {
            auto from = page;
            click(originalAspect ? 80 : 34, 20);
            if (page != Screen::Settings) return false;
            click(320, 65);
            if (settingsTab(setting) != 1) return false;
            click(185, 65);
            int prev = language;
            click(532, 110);
            if (language != (prev + 1) % 5) return false;
            click(360, 110);
            back();
            return page == from && language == prev;
        };
        const auto alt = []() {
            SendMessageW(window, WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
            SendMessageW(window, WM_SYSKEYUP, VK_RETURN, 1 << 29);
            step();
        };
        alt();
        if (!fullscreen || page != Screen::Title || IsWindowVisible(window)) return 101;
        alt();
        RECT rc{};
        GetClientRect(window, &rc);
        if (fullscreen || rc.right != 960 || rc.bottom != 540) return 102;
        for (int side = WMSZ_LEFT; side <= WMSZ_BOTTOMRIGHT; ++side) {
            RECT trial{10, 20, 1187, 781};
            if (!SendMessageW(window, WM_SIZING, side, LPARAM(&trial)) ||
                (trial.right - trial.left) * 9 != (trial.bottom - trial.top) * 16) return 103;
        }
        if (!pc()) return 104;
        click(firstGame ? 180 : 460, 151);
        if (page != Screen::Logo) return 105;
        click(320, 180);
        if (page != Screen::Opening) return 106;
        click(320, 180);
        for (int i = 0; i < 80 && (page == Screen::Opening || views.direction); ++i) step();
        if (page != Screen::OriginalTitle) return 107;
        drawPage(1);
        if (regions.size() != 1 || regions.front().key != 'Z') return 108;
        click(320, 250);
        if (page != Screen::TitleMenu || !pc()) return 109;
        click(320, 179);
        if (page != Screen::Story) return 109;
        back();
        if (page != Screen::TitleMenu) return 109;
        click(320, 241);
        if (page != Screen::GameOptions) return 110;
        click(320, 278);
        if (page != Screen::PadLayout) return 111;
        drawPage(1);
        const auto p = activePad()[4];
        int x = 116 + int((p.x + 38) * .85f), y = 37 + int((p.y + 38) * .85f);
        event(WM_LBUTTONDOWN, x, y);
        event(WM_MOUSEMOVE, x + 17, y - 17);
        event(WM_LBUTTONUP, x + 17, y - 17);
        if (movingPad || activePad()[4].x != p.x + 20 || activePad()[4].y != p.y - 20) return 112;
        click(448, 18);
        if (!showTouch) return 113;
        back();
        back();
        click(320, 148);
        if (page != Screen::Select || !pc()) return 114;
        click(460, 92);
        if (stage != 0) return 127;
        click(460, 119);
        if (stage != (stageLimit() > 1 ? 1 : 0)) return 128;
        const int initialMode = mode;
        click(320, 275);
        if (mode == initialMode) return 129;
        click(96, 275);
        if (mode != initialMode) return 130;
        click(280, 128);
        if (hero != 1) return 115;
        click(chosen ? 280 : 120, 128);
        if (hero != chosen) return 116;
        start(1, hero);
        page = Screen::Game;
        for (int i = 0; i < 60; ++i) step();
        drawPage(1);
        fprintf(stderr, "pointer controls mask %u\n", touchMask());
        if (state() != 2 || (touchMask() & 27) != 27) return 117;
        auto pad = [&](int id, UINT msg, int dx = 0, int dy = 0) {
            auto point = activePad()[id];
            event(msg, 50 + int((point.x + padSize[id] / 2) * 1.125f) + dx,
                  int((point.y + padSize[id] / 2) * 1.125f) + dy);
        };
        pad(4, WM_LBUTTONDOWN, 28);
        step();
        if (!keys[VK_RIGHT] || keys[VK_LEFT]) return 118;
        pad(4, WM_MOUSEMOVE, -27, -27);
        step();
        if (keys[VK_RIGHT] || !keys[VK_LEFT] || !keys[VK_UP]) return 119;
        pad(4, WM_LBUTTONUP);
        step();
        if (keys[VK_LEFT] || keys[VK_UP] || heldControl != -1) return 120;
        for (int id : {0, 1, 2}) {
            drawPage(1);
            if (!(touchMask() & (1u << id))) continue;
            pad(id, WM_LBUTTONDOWN);
            step();
            if (!keys["XZC"[id]]) return 121;
            pad(id, WM_LBUTTONUP);
            step();
        }
        drawPage(1);
        pad(3, WM_LBUTTONDOWN);
        pad(3, WM_LBUTTONUP);
        step();
        if (page != Screen::Paused || !pc()) return 122;
        drawPage(1);
        capture();
        click(399, firstGame ? 154 : 188);
        if (page != Screen::Help) return 131;
        const int firstTip = helpPage;
        drawPage(1);
        SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
        step();
        if (helpPage == firstTip) return 132;
        back();
        click(399, 276);
        if (page != Screen::ConfirmExit || confirmYes) return 123;
        click(416, 233);
        if (page != Screen::Paused) return 124;
        click(399, 70);
        if (page != Screen::Game) return 125;
        showTouch = false;
        drawPage(1);
        if (!regions.empty()) return 126;
        return glGetError() != 0;
    }
    if (count == -50 && argc > 6 && hasGame(firstGame)) {
        const int preview = atoi(argv[6]);
        language = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 0;
        controls = Controls(argc > 8 ? clamp(atoi(argv[8]), 0, 3) : 1);
        originalAspect = argc > 9 && atoi(argv[9]);
        japaneseI = firstGame && argc > 10 && atoi(argv[10]);
        auto press = [](int code) {
            pressed[code] = true;
            step();
        };
        auto show = [&](int id) {
            drawPage(1);
            if (id == preview)
                capture();
        };
        drawPage(1);
        for (const auto &hit : regions)
            if (hit.key == 'I' || hit.key == 'C') return 221;
        for (int shortcut : {'I', 'C'}) {
            press(shortcut);
            if (page != Screen::Title) return 221;
        }
        openTitleMenu();
        for (int shortcut : {'I', 'C'}) {
            press(shortcut);
            if (page != Screen::Story) return 221;
            press(VK_ESCAPE);
            if (page != Screen::TitleMenu) return 221;
        }
        const int backKey = controls == Controls::Keyboard ? VK_ESCAPE : ControllerBack;
        press(backKey);
        if (page != Screen::OriginalTitle) return 221;
        press('Z');
        if (page != Screen::TitleMenu || titleRow) return 221;
        press(VK_DOWN);
        press('Z');
        if (page != Screen::Story) return 221;
        press(backKey);
        press(VK_DOWN);
        press('Z');
        if (page != Screen::Extras) return 222;
        press(VK_UP);
        press(VK_UP);
        show(1);
        press('Z');
        if (page != Screen::Help || helpPage || (firstGame && helpCount() != 29)) return 223;
        for (int i = 0; i < helpCount(); ++i) {
            if (helpPage != i) return 224;
            show(i == 0 ? 2 : i == 10 ? 3 : -1);
            press(VK_RIGHT);
        }
        if (helpPage) return 225;
        if (firstGame) {
            for (int n : {10, 13, 16, 19, 22, 25, 28, 0}) {
                press(VK_NEXT);
                if (helpPage != n) return 226;
            }
            press(VK_PRIOR);
            if (helpPage != 28) return 227;
        } else {
            press(VK_NEXT);
            if (helpPage <= 0 || helpPage >= helpCount() - 1) return 226;
            press(VK_NEXT);
            if (helpPage != helpCount() - 1) return 227;
        }
        press(backKey);
        if (page != Screen::Extras) return 228;
        press(backKey);
        if (page != Screen::TitleMenu || titleRow != 2) return 229;
        show(4);
        start(1, hero);
        page = Screen::Game;
        for (int i = 0; i < 60; ++i) step();
        if (state() != 2) return 230;
        press(VK_RETURN);
        const auto frozen = frame;
        if (page != Screen::Paused || pauseRow) return 231;
        show(0);
        const auto actions = menuActions(page);
        for (int i = 1; i < actions.count; ++i) {
            press(VK_DOWN);
            show(i == 1 ? 5 : -1);
            press('Z');
            switch (actions.items[i]) {
            case Action::Help:
                if (page != Screen::Help || helpPage != helpCount() - 1) return 232;
                show(6);
                press('Z');
                if (helpPage != 0) return 233;
                break;
            case Action::Options:
                if (page != Screen::GameOptions) return 234;
                show(7);
                break;
            case Action::Settings:
                if (page != Screen::Settings || setting != 0) return 235;
                show(8);
                press(VK_NEXT);
                if (setting != 1) return 236;
                show(9);
                press(VK_NEXT);
                press(VK_DOWN);
                if (setting != 10) return 237;
                show(10);
                press(VK_DOWN);
                if (setting != 0) return 238;
                for (int id : settingOrder) {
                    if (!visibleSetting(id)) continue;
                    if (setting != id) return 239;
                    press(VK_DOWN);
                }
                if (setting != 0) return 240;
                break;
            case Action::Retry:
                if (page != Screen::ConfirmRetry || confirmYes) return 241;
                show(11);
                break;
            case Action::Exit:
                if (page != Screen::ConfirmExit || confirmYes) return 242;
                break;
            case Action::SaveReplay:
                if (firstGame || page != Screen::Replays) return 243;
                show(12);
                break;
            case Action::Upgrades:
                if (firstGame || page != Screen::Custom || !upgradeMenu().readOnly) return 244;
                break;
            default: return 245;
            }
            press(backKey);
            if (page != Screen::Paused || pauseRow != i || frame != frozen) return 246;
        }
        press(VK_DOWN);
        if (pauseRow) return 247;
        press(VK_DOWN);
        padState[VK_RETURN] = true;
        press(VK_RETURN);
        padState[VK_RETURN] = false;
        if (page != Screen::Game) return 248;
        press(VK_ESCAPE);
        if (pauseRow) return 249;
        press('Z');
        if (page != Screen::Game) return 250;
        press(VK_ESCAPE);
        press(VK_DOWN);
        press('Z');
        press(VK_LEFT);
        press('Z');
        if (page != Screen::Game || frame != 1) return 251;
        fprintf(stderr, "checked %d pause rows, %d help pages\n", actions.count, helpCount());
        return glGetError() != 0;
    }
    if (count == -49 && argc > 6 && firstGame && hasGame(true)) {
        const int preview = atoi(argv[6]);
        const int lang = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 1;
        language = lang;
        controls = Controls::Xbox;
        originalAspect = argc > 8 && atoi(argv[8]);
        auto press = [](int code) {
            pressed[code] = true;
            step();
        };
        if (japaneseI)
            return 213;
        press(VK_TAB);
        press(VK_DOWN);
        press(VK_DOWN);
        press(VK_RIGHT);
        if (setting != 9 || !japaneseGameI() || language != lang)
            return 214;
        FILE *prefs = tmpfile();
        if (!prefs)
            return 215;
        writeSettings(prefs);
        rewind(prefs);
        japaneseI = false;
        readSettings(prefs);
        fclose(prefs);
        if (!japaneseGameI() || language != lang)
            return 216;
        if (preview)
            press(VK_TAB);
        switch (preview) {
        case 2: reachTitle(); break;
        case 3:
            openTitleMenu();
            press('I');
            if (page != Screen::Story) return 219;
            scrollText = storyScrollLimit(false);
            break;
        case 4: page = Screen::Custom; break;
        case 5:
            start(1, hero, true);
            page = Screen::Game;
            for (int i = 0; i < 55; ++i)
                step();
            if (state() != 0 || views.tipIndex < 0)
                return 217;
            break;
        case 6: page = Screen::ConfirmExit; break;
        case 7: page = Screen::GameOptions; optionRow = 3; break;
        case 8: page = Screen::End; scrollText = storyScrollLimit(true); break;
        case 9:
            if (!hasGame(false))
                return 218;
            press(VK_RIGHT);
            if (firstGame || japaneseGameI() || language != lang)
                return 219;
            openTitleMenu();
            press('I');
            if (page != Screen::Story) return 219;
            break;
        case 10:
            press(VK_TAB);
            press(VK_DOWN);
            press(VK_DOWN);
            press(VK_LEFT);
            if (japaneseI || language != lang)
                return 220;
            break;
        case 11: openTitle(); break;
        case 12: openTitleMenu(); break;
        case 13:
        case 14:
            // Enter Japanese via the game's own language row, then leave it.
            openTitleMenu();
            press('O');
            for (int i = 0; i < 3; ++i) press(VK_DOWN);
            press(VK_LEFT);
            if (page != Screen::GameOptions || optionRow != 3 || japaneseI || language != 4)
                return 220;
            if (preview == 13) {
                press(VK_RIGHT);
                if (!japaneseGameI() || language != 4) return 220;
            }
            break;
        case 15: page = Screen::ConfirmNew; break;
        case 16: page = Screen::Extras; break;
        case 17: page = Screen::Records; break;
        case 18: page = Screen::PadLayout; break;
        }
        drawPage(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -46 && argc > 6) {
        if (!hasGame(firstGame))
            return 162;
        const int preview = atoi(argv[6]);
        language = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 0;
        controls = Controls(argc > 8 ? clamp(atoi(argv[8]), 0, 3) : 1);
        originalAspect = argc > 9 && atoi(argv[9]);
        auto press = [](int key) {
            pressed[key] = true;
            step();
        };
        auto shot = [&](int screen) {
            if (screen == preview) {
                drawPage(1);
                capture();
            }
        };
        const int base = profile();
        openTitleMenu();
        press('X');
        press(VK_DOWN);
        press('Z');
        press(VK_RIGHT);
        press(VK_RIGHT);
        if (page != Screen::Custom || itemRow != 2 || !upgradeMenu().bothHeroes)
            return 189;
        shot(0);
        press('Z');
        if (hero != 0 || upgrades || profile() != base || upgradeMenu().checked != 4)
            return 190;
        shot(1);
        press('Z');
        if (upgradeMenu().checked || upgrades || profile() != base)
            return 197;
        press('Z');
        press(VK_ESCAPE);
        shot(2);
        press(VK_ESCAPE);
        press(VK_RETURN);
        press(VK_RIGHT);
        if (page != Screen::Select || hero != 1 || upgrades != 4 || profile() != base + 2)
            return 191;
        press('X');
        press('Z');
        press(VK_LEFT);
        press('Z');
        if (page != Screen::Custom || upgradeMenu().bothHeroes || weaponChoices != 4 || upgrades != 4)
            return 192;
        shot(3);
        press(VK_ESCAPE);
        press(VK_ESCAPE);
        press(VK_ESCAPE);
        press('X');
        press('Z');
        press('Z');
        if (page != Screen::Custom || hero != 1 || upgradeMenu().checked != 6 || upgrades != 4)
            return 193;
        shot(4);
        press(VK_ESCAPE);
        press(VK_ESCAPE);
        press(VK_RETURN);
        press(VK_LEFT);
        if (page != Screen::Select || hero != 0 || upgrades != 2)
            return 194;
        press('X');
        press('Z');
        press(VK_RIGHT);
        press('Z');
        if (weaponChoices != 6 || upgrades != 2)
            return 195;
        shot(5);
        press(VK_ESCAPE);
        press(VK_ESCAPE);
        press(VK_RIGHT);
        press(VK_RETURN);
        if (page != Screen::Game || hero != 1 || upgrades != 4 || profile() != base + 2)
            return 196;
        fprintf(stderr, "both weapons configured, second hero active\n");
        return glGetError() != 0;
    }
    if (count == -45 && argc > 7) {
        if (!hasGame(firstGame))
            return 162;
        const int steps = atoi(argv[6]), skip = atoi(argv[7]);
        japaneseI = firstGame && argc > 13 && atoi(argv[13]);
        language = argc > 8 ? clamp(atoi(argv[8]), 0, 4) : 1;
        originalAspect = argc > 9 && atoi(argv[9]);
        showTouch = argc > 10 && atoi(argv[10]);
        controls = Controls(argc > 11 ? clamp(atoi(argv[11]), 0, 3) : 0);
        pressed[VK_RETURN] = true;
        step();
        for (int i = 0; i < 40; ++i)
            step();
        if (page != Screen::Opening || frame != 1 || play || !views.openingHeight)
            return 185;
        for (int i = 1; i < steps; ++i) {
            if (i == skip)
                pressed['Z'] = true;
            const auto prior = page;
            step();
            if (prior != page)
                fprintf(stderr, "transition %u\n", frame);
        }
        fprintf(stderr, "tick %u title %d text %d y %d fade %d\n", frame, page == Screen::OriginalTitle,
                views.openingHeight, views.openingY, views.fade);
        const bool captureReturn = argc > 12 && atoi(argv[12]);
        if (!captureReturn) {
            drawPage(1);
            capture();
        }
        if (page == Screen::OriginalTitle && !views.fade) {
            pressed[VK_RETURN] = true;
            step();
            if (page != Screen::TitleMenu)
                return 186;
            pressed[VK_RETURN] = true;
            step();
            if (page != Screen::Select)
                return 186;
            pressed[VK_ESCAPE] = true;
            step();
            if (page != Screen::TitleMenu || views.openingHeight)
                return 187;
            if (skip == 1) {
                for (int key : {VK_RETURN, VK_RETURN, VK_ESCAPE, int('Q'), VK_LEFT, VK_RETURN}) {
                    pressed[key] = true;
                    step();
                }
                for (int i = 0; i < 50; ++i)
                    step();
                if (page != Screen::OriginalTitle || play || views.openingHeight || views.fade || !titleLoaded())
                    return 188;
                drawPage(1);
                if (captureReturn)
                    capture();
                fprintf(stderr, "returned to title %u\n", frame);
            }
        }
        return glGetError() != 0;
    }
    if (count == -44 && argc > 6) {
        limitedFX = atoi(argv[6]) != 0;
        const bool attack = argc <= 7 || atoi(argv[7]);
        start(stage, hero);
        auto digest = [](U address, U size) {
            U value = 2166136261u;
            for (U i = 0; i < size; i += 4)
                value = (value ^ M(address + i)) * 16777619u;
            return value;
        };
        for (int i = 0; i < 320; ++i) {
            keys[VK_RIGHT] = i > (firstGame ? 35 : 100);
            keys['X'] = attack && i >= 60 && i % 5 != 0;
            keys['C'] = attack && (i == 155 || i == 234);
            keys['Z'] = attack && (i == 170 || i == 177);
            U result = tick();
            U player = M(play + (firstGame ? 0x22a0 : 0x21ac));
            fprintf(stderr, "sim %d %u %u %d %d %u %u %u %08x %08x\n", i, result, state(),
                    int(M(player + 4)), int(M(player + 8)), lives(), scoreNow(), timeLeft(),
                    digest(play, 0x6180), digest(player, 0x298));
            if (result != 3)
                break;
        }
        presentFrame(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -43 && argc > 9) {
        const int chosen = hero, target = atoi(argv[6]);
        if (target < 0 || target >= modeCount())
            return 170;
        language = clamp(atoi(argv[7]), 0, 4);
        controls = Controls(clamp(atoi(argv[8]), 0, 3));
        originalAspect = atoi(argv[9]) != 0;
        const int prev = controls == Controls::Keyboard ? 'Q' : VK_PRIOR;
        const int next = controls == Controls::Keyboard ? 'E' : VK_NEXT;
        auto press = [](int key) {
            pressed[key] = true;
            step();
        };
        openTitle();
        page = Screen::Custom;
        itemRow = 2 - chosen;
        press('Z');
        if (upgrades)
            return 176;
        itemRow = 1 + chosen;
        press('Z');
        if (upgrades != (2u << chosen))
            return 177;
        page = Screen::Select;
        press(VK_RIGHT);
        if (upgrades || hero == chosen)
            return 178;
        press(VK_LEFT);
        if (upgrades != (2u << chosen) || hero != chosen)
            return 179;
        page = Screen::Custom;
        press('Z');
        page = Screen::Select;
        pressed[prev] = true;
        press(next);
        if (mode != 0 || hero != chosen)
            return 171;
        for (int dir : {-1, 1}) {
            for (int i = 1; i <= modeCount(); ++i) {
                press(dir < 0 ? prev : next);
                const int expected = (modeCount() + dir * i) % modeCount();
                if (page != Screen::Select || mode != expected || hero != (skeletonMode() ? 0 : chosen) ||
                    stage >= stageLimit())
                    return 172;
                if (skeletonMode()) {
                    press(VK_RIGHT);
                    if (hero != 0)
                        return 173;
                }
            }
        }
        for (int i = 0; i < target; ++i)
            press(next);
        drawPage(1);
        capture();
        press(VK_RETURN);
        if (page != Screen::Game || mode != target || M(game + (firstGame ? 0x2c : 0xa8)) != U(target))
            return 174;
        finishIntro();
        if (state() == 0)
            press('Z');
        for (int i = 0; i < 150 && state() != 2; ++i)
            step();
        return state() == 2 && !glGetError() ? 0 : 175;
    }
    if (count == -41) {
        firstGame = builtGames == 1;
        if (builtGames != 3) {
            pressed[VK_RIGHT] = true;
            step();
            if (!hasGame(firstGame)) return 160;
            pressed[VK_LEFT] = true;
            step();
            if (!hasGame(firstGame)) return 161;
        }
        music(100);
        if (!testSelectorAudio())
            return 163;
        fprintf(stderr,"installed %d\n",builtGames);
        drawPage(1);
        capture();
        openTitle();
        return glGetError() || !hasGame(firstGame);
    }
    if (!hasGame(firstGame))
        return 162;
    if (count == -40) {
        readPrefs();
        fprintf(stderr, "startup language %d\n", language);
        return 0;
    }
    if (count == -39 && firstGame && argc > 6) {
        // Exercise the translated loss-of-life entry, including keyboard
        // decisions. No progress path is opened by this test.
        const int scenario = clamp(atoi(argv[6]), 0, 4);
        language = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 1;
        const U threshold[] = {2, 2, 2, 3, 2, 1};
        const U checkpoint = threshold[stage] - (scenario == 3);
        page = Screen::Game;
        start(stage, hero);
        for (int i = 0; i < 60; ++i)
            step();
        if (state() != 2)
            return 152;
        M(play + 0x5548) = checkpoint;
        M(play + 0x1f8) = scenario >= 3 ? 1 : 0;
        M(play + 0x1f4) = 12345;
        M(play + 0x284) = 687;
        M(game + 0x24) = 9;
        M(game + 0x28) = 2;
        run(0x32514, play, 0, 0, 0, 0, 0);
        if (scenario < 3) {
            for (int i = 0; i < 65 && state() == 4; ++i)
                step();
            if (!continuePrompt() || !views.yes || scoreNow() != 12345)
                return 153;
            if (scenario == 2) {
                pressed[VK_RIGHT] = true;
                step();
                if (views.yes)
                    return 154;
            }
            if (scenario) {
                pressed[VK_RETURN] = true;
                for (int i = 0; i < 90 && page == Screen::Game && state() == 4; ++i)
                    step();
                if (scratch(0x10a) != 12345 || M(play + 0x284) != 687)
                    return 155;
                if (scenario == 2 && page != Screen::Records)
                    return 156;
            }
        }
        if (scenario == 1 || scenario >= 3) {
            bool general = scenario == 3;
            if (page != Screen::Game || state() != 0 || M(play + 0x5548) != checkpoint ||
                lives() != (scenario == 1 ? 3u : 0u) || scoreNow() != (scenario == 1 ? 0u : 12345u) ||
                views.tipGroup != (general ? 0 : stage + 1) || views.tipIndex != (general ? 9 : 2) ||
                M(game + 0x24) != (general ? 0u : 9u) || M(game + 0x28) != (general ? 2u : 0u))
                return 157;
            for (int i = 0; i < 105; ++i)
                step();
            if (state() != 0)
                return 158;
        }
        drawPage(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -37 && argc >= 9) {
        // Sample a fixed simulation step at arbitrary phases of presentation.
        const bool map = atoi(argv[6]) == 0;
        const int steps = clamp(atoi(argv[7]), 1, 500);
        originalAspect = argc > 9 && atoi(argv[9]);
        page = Screen::Game;
        start(stage, hero, map);
        for (int i = 0; i < steps; i++) {
            keys[VK_RIGHT] = !map && i > 40;
            keys['X'] = !map && i >= 55 && i % 10 < 6;
            tick();
        }
        if (state() != (map ? 0 : 2))
            return 136;
        const U before = frame;
        drawPage(clamp(atoi(argv[8]), 0, 1000) / 1000.f);
        capture();
        return glGetError() || frame != before;
    }
    if (count == -35) {
        for (language = 0; language < 5; ++language) {
            originalAspect = true;
            for (helpPage = 0; helpPage < helpCount(); ++helpPage)
                menu(Screen::Help, stage, hero, false, Controls::Keyboard);
            fprintf(stderr, "font language %d pages %d\n", language, helpCount());
            helpPage = 0;
            for (auto panel : {Screen::Title, Screen::OriginalTitle, Screen::TitleMenu, Screen::Select, Screen::Settings,
                               Screen::GameOptions, Screen::Extras, Screen::Services, Screen::ConfirmNew,
                               Screen::ConfirmExit, Screen::Over, Screen::Clear, Screen::Paused}) {
                menu(panel, stage, hero, false, Controls::Keyboard);
                menu(panel, stage, hero, false, Controls::Xbox);
            }
        }
        originalAspect = false;
        language = 0;
        menu(Screen::ConfirmExit, stage, hero, false, Controls::Xbox);
        capture();
        return glGetError() != 0;
    }
    if (count == -34) {
        const int preview = argc > 6 ? atoi(argv[6]) : 0;
        const int lang = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 1;
        controls = Controls(argc > 8 ? clamp(atoi(argv[8]), 0, 3) : 0);
        originalAspect = argc > 9 && atoi(argv[9]);
        auto press = [](int code) {
            pressed[code] = true;
            step();
        };
        auto shot = [&]() {
            language = lang;
            drawPage(1);
            capture();
            return glGetError() != 0;
        };
        openTitleMenu();
        if (page != Screen::TitleMenu)
            return 116;
        if (preview == 1)
            return shot();
        press('O');
        if (page != Screen::GameOptions || optionRow != 0)
            return 117;
        if (preview == 2)
            return shot();
        press(VK_RIGHT);
        press(VK_DOWN);
        press(VK_LEFT);
        press(VK_DOWN);
        press(VK_RETURN);
        auto &o = activeOptions();
        if (o.music != 3 || o.effects != 1 || o.vibration || !testGameVolume())
            return 118;
        press(VK_DOWN);
        for (int i = 0; i < (firstGame ? 6 : 3); ++i)
            press(VK_RIGHT);
        if (language != 1 || japaneseGameI())
            return 119;
        if (preview == 3)
            return shot();
        press(ControllerBack);
        if (page != Screen::TitleMenu)
            return 120;
        showTouch = true;
        start(0, 0);
        page = Screen::Game;
        for (int i = 0; i < 60; ++i)
            step();
        if (state() != 2)
            return 121;
        U frozen = frame;
        press(VK_RETURN);
        if (page != Screen::Paused)
            return 122;
        if (preview == 4)
            return shot();
        if (!firstGame) {
            const U flags = upgrades;
            press(VK_PRIOR);
            if (page != Screen::Custom || !upgradeMenu().readOnly)
                return 206;
            press(VK_RIGHT);
            press('Z');
            if (preview == 8)
                return shot();
            press(VK_ESCAPE);
            if (page != Screen::Paused || frame != frozen || flags != upgrades || weaponChoices)
                return 207;
        }
        press(VK_NEXT);
        if (page != Screen::GameOptions || returnPage != Screen::Paused)
            return 123;
        press(VK_RIGHT);
        if (o.music || !testGameVolume())
            return 124;
        const auto &defaults = firstGame ? defaultPadI : defaultPad;
        {
            press(VK_UP);
            press(VK_RETURN);
            if (page != Screen::PadLayout)
                return 125;
            press('X');
            if (showTouch)
                return 134;
            press('X');
            if (!showTouch)
                return 135;
            if (preview == 5)
                return shot();
            for (int i = 0; i < 5; ++i) {
                press(VK_RETURN);
                press(VK_LEFT);
                press(ControllerBack);
                if (movingPad || activePad()[i].x != defaults[i].x)
                    return 126;
                press(VK_RETURN);
                press(VK_LEFT);
                press(VK_UP);
                if (preview == 6 && i == 4)
                    return shot();
                press(VK_RETURN);
                U obj = M(play + (firstGame ? 0x58 : 0xa8) + 4 * i);
                U px = i == 4 ? (firstGame ? 0x168 : 0x10) : 0xc;
                U py = i == 4 ? (firstGame ? 0x170 : 0x18) : 0x10;
                if (M(obj + px) != U(defaults[i].x - 4) || M(obj + py) != U(defaults[i].y - 4))
                    return 127;
                press(VK_RIGHT);
            }
            press('C');
            if (activePad()[0].x != defaults[0].x || activePad()[4].y != defaults[4].y)
                return 128;
            press(VK_RETURN);
            for (int i = 0; i < 30; ++i)
                press(VK_LEFT);
            press(VK_RETURN);
            press(VK_ESCAPE);
        }
        press(VK_ESCAPE);
        if (page != Screen::Paused || frame != frozen)
            return 129;
        auto prefs = tmpfile();
        if (!prefs)
            return 130;
        writeSettings(prefs);
        rewind(prefs);
        activePad() = defaults;
        o = {};
        readSettings(prefs);
        fclose(prefs);
        const auto &other = gameOptions[firstGame ? 1 : 0];
        if (o.music || o.effects != 1 || o.vibration || other.music != 2 || other.effects != 2 ||
            !other.vibration || !testGameVolume() || activePad()[0].x != defaults[0].x - 120)
            return 131;
        press(VK_ESCAPE);
        for (int i = 0; i < 5; ++i)
            step();
        if (page != Screen::Game || state() != 2)
            return 132;
        if (preview == 7) {
            start(0, 0);
            for (int i = 0; i < 66; ++i)
                step();
        }
        if (M(M(play + (firstGame ? 0x58 : 0xa8)) + 0xc) != U(defaults[0].x - 120))
            return 133;
        return shot();
    }
    if (count == -33) {
        openTitle();
        pressed['Z'] = true;
        step();
        if (!isIntro())
            return 110;
        for (int i = 0; i < 30; i++)
            step();
        pressed['Z'] = true;
        step();
        for (int i = 0; i < 90 && isIntro(); ++i)
            step();
        if (state() != 0)
            return 111;
        pressed['Z'] = true;
        step();
        for (int i = 0; i < 100 && state() != 2; ++i)
            step();
        if (state() != 2 || stage != 0 || lives() != 3)
            return 112;
        drawPage(1);
        capture();
        return 0;
    }
    if (count == -32) {
        if (!firstGame) {
            openTitle();
            auto press = [](int k) {
                pressed[k] = true;
                step();
            };
            press('X');
            if (page != Screen::Extras)
                return 90;
            press(VK_RIGHT);
            press(VK_DOWN);
            press('Z');
            if (page != Screen::Custom)
                return 91;
            for (int i = 0; i < 7; ++i)
                press(VK_RIGHT);
            press('Z');
            press(VK_ESCAPE);
            press(VK_ESCAPE);
            press(VK_RETURN);
            if (page != Screen::Game || mode != 1 || upgrades != 128 || profile() != 3)
                return 92;
            press('Z');
            for (int i = 0; i < 120 && state() != 2; ++i)
                step();
            if (state() != 2)
                return 93;
            U pl = M(play + 0x21ac), before = M(pl + 0x210);
            press(VK_NEXT);
            if (M(pl + 0x210) == before)
                return 94;
            for (int i = 0; i < 150; ++i) {
                held[VK_RIGHT] = i < 85;
                held['X'] = i % 3;
                held['Z'] = i == 34;
                step();
            }
            U x = M(pl + 4), y = M(pl + 8), weapon = M(pl + 0x210), points = scoreNow(), f = frame,
              st = state();
            press(VK_ESCAPE);
            press('X');
            press('Z');
            if (feedback != 1)
                return 95;
            ReplayInfo meta{};
            if (!replayInfo(0, meta) || meta.hero != hero || meta.stage != stage ||
                meta.mode != mode || !meta.date[0])
                return 180;
            press(VK_UP);
            if (replaySlot != replaySlots - 1)
                return 208;
            press('Z');
            ReplayInfo sixth{};
            if (feedback != 1 || !replayInfo(replaySlot, sixth) || strcmp(meta.date, sixth.date))
                return 209;
            press(VK_DOWN);
            press(VK_DELETE);
            if (page != Screen::ConfirmDelete || confirmYes)
                return 181;
            press('Z');
            if (page != Screen::Replays || !replayExists(0))
                return 182;
            press('C');
            press(VK_LEFT);
            press('Z');
            if (page != Screen::Replays || feedback != 3 || replayExists(0))
                return 183;
            press('Z');
            if (feedback != 1)
                return 184;
            press(VK_ESCAPE);
            press('Q');
            press(VK_LEFT);
            press('Z');
            if (page != Screen::OriginalTitle)
                return 96;
            press(VK_RETURN);
            press(VK_RETURN);
            selectHero(1);
            stage = 2; // The recording starts on stage zero.
            press('X');
            press(VK_DOWN);
            press(VK_DOWN);
            press('Z');
            if (page != Screen::Replays)
                return 97;
            press(VK_UP);
            press('Z');
            if (!replaying || hero || stage)
                return 210;
            press(VK_ESCAPE);
            if (replaying || page != Screen::Replays || hero != 1 || stage != 2 || mode != 1 || upgrades != 128)
                return 211;
            press(VK_DOWN);
            press('Z');
            if (!replaying)
                return 98;
            for (U i = 1; i < f; ++i)
                step();
            pl = M(play + 0x21ac);
            if (page != Screen::Replays || replaying || hero != 1 || stage != 2 || mode != 1 || upgrades != 128 ||
                x != M(pl + 4) || y != M(pl + 8) ||
                weapon != M(pl + 0x210) || points != scoreNow() || st != state() || frame != f)
                return 99;
            fprintf(stderr, "replay %u ticks, x %u y %u weapon %u score %u\n", f, x, y, weapon, points);
            mode = upgrades = 0;
        }
        start(0, 0);
        run(firstGame ? 0x3add8 : 0x2bb68, game, 12345, 1, 0, 0, 0);
        if (firstGame)
            run(0x3aeb4, game, 203, 1, 0, 0, 0);
        saveRanks();
        if (firstGame) {
            readBoards();
            if (scratch(5) != 203 || scratch(0x19) != 1)
                return 150;
        }
        if (scratch(0x10a) != 12345 || scratch(0x11e) != 1)
            return 100;
        mode = 1;
        start(0, 0);
        if (scratch(0x10a) != 0)
            return 101;
        writeScratch(0x132, 3);
        if (stageLimit() != 3)
            return 102;
        mode = 0;
        if (stageLimit() != 1)
            return 103;
        if (firstGame) {
            page = Screen::Records;
            pressed[VK_RIGHT] = true;
            step();
            if (!rankByTime)
                return 151;
        }
        menu(Screen::Records, 0, 0, false);
        capture();
        return glGetError() != 0;
    }
    if (count == -31 && argc > 6) {
        const Screen panels[] = {Screen::Logo, Screen::OriginalTitle, Screen::Extras,   Screen::Records,
                                 Screen::Help, Screen::Custom,        Screen::Services, Screen::Replays,
                                 Screen::ConfirmDelete};
        language = argc > 7 ? clamp(atoi(argv[7]), 0, 4) : 0;
        controls = Controls(argc > 8 ? clamp(atoi(argv[8]), 0, 3) : 0);
        helpPage = argc > 9 ? clamp(atoi(argv[9]), 0, helpCount() - 1) : 0;
        itemRow = argc > 9 ? clamp(atoi(argv[9]), 0, firstGame ? 5 : 7) : 0;
        if (argc > 10)
            upgrades = unsigned(atoi(argv[10])) & (firstGame ? 63u : 255u);
        if (argc > 11)
            originalAspect = atoi(argv[11]) != 0;
        extraRow = clamp(itemRow, 0, firstGame ? 4 : 5);
        replaySlot = clamp(itemRow, 0, replaySlots - 1);
        menu(panels[clamp(atoi(argv[6]), 0, 8)], stage, hero, false, controls);
        capture();
        return glGetError() != 0;
    }
    if (count == -30 && argc >= 8) {
        int route = atoi(argv[6]), n = atoi(argv[7]);
        if (argc > 8)
            mode = atoi(argv[8]);
        if (argc > 9)
            upgrades = atoi(argv[9]);
        if (argc > 10)
            language = clamp(atoi(argv[10]), 0, 4);
        showTouch = argc > 11 && atoi(argv[11]);
        originalAspect = argc > 12 && atoi(argv[12]);
        japaneseI = firstGame && argc > 13 && atoi(argv[13]);
        start(stage, hero, route == 0);

        if (route > 0) {
            for (int i = 0; i < 60; i++)
                tick();
            if (route == 1 || route == 2)
                testNearDoor();
            if (route <= 3)
                run(firstGame ? 0x35004 : 0x23dbc, play, route - 1, 0, 0, 0, 0);
        }
        if (route == 6 && !firstGame) {
            run(0x26d9c, play, 0, 0, 0, 0, 0);
            for (int i = 0; i < 5; i++)
                run(0x26de0, play, 0, 0, 0, 0, 0);
            if (views.lancelot != (mode == 3) || views.opacity != 255)
                return 106;
        }
        U last = ~0u;
        for (int i = 0; i < n; ++i) {
            if (route == 4 || route == 5) {
                keys[VK_RIGHT] = i > 40;
                keys['X'] = i > 44;
                keys['Z'] = i % 30 == 0 || i % 30 == 7;
            }
            if (route > 3 && state() == 4 && views.over == 65)
                views.decision = route - 3;
            U res = tick();
            U st = rawStage();
            if (i % 100 == 0 || state() + st * 10 != last || res != 3)
                fprintf(stderr, "route %d stage %u state %u result %u sub %u lives %u\n", i, st, state(), res,
                        M(play + (firstGame ? 0x53e8 : 0x60e4)), lives());
            last = state() + st * 10;
            if (res != 3)
                break;
        }
        fprintf(stderr, "final stage %d state %u credits %d card %d points %u\n", rawStage(), state(),
                views.credits, views.background, scoreNow());
        page = Screen::Game;
        if (!firstGame && route == 1 && n == 50) {
            if (!views.replayButton)
                return 113;
            pressed['X'] = true;
            step();
            if (page != Screen::Replays || returnPage != Screen::Game)
                return 114;
            pressed[VK_ESCAPE] = true;
            step();
            if (page != Screen::Game || state() != 5)
                return 115;
        }
        if (argc > 14) {
            resolution = clamp(atoi(argv[14]), 0, nativeResolution);
            integerScale = argc > 15 && atoi(argv[15]);
            output();
            if (resolution != atoi(argv[14])) return 116;
        }
        drawPage(1);
        endOutput();
        capture();
        return glGetError() != 0;
    }
    if (count == -22 && argc > 7) {
        const int flags = atoi(argv[6]), preview = atoi(argv[7]);
        if (language != 1 || showTouch || originalAspect)
            return 75;
        auto press = [](int code) {
            pressed[code] = true;
            step();
        };
        if (preview >= 0) {
            start(stage, hero);
            page = Screen::Game;
            for (int i = 0; i < 50; ++i)
                step();
            press(VK_ESCAPE);
        }
        const U frozen = frame;
        press(VK_TAB);
        press('E');
        press(VK_DOWN);
        press(VK_DOWN);
        if (setting != 7)
            return 76;
        if (flags & 1)
            press(VK_RIGHT);
        press('Q');
        press(VK_DOWN);
        if (flags & 2)
            press(VK_LEFT);
        if (page != Screen::Settings || frame != frozen || setting != 8)
            return 76;
        FILE *prefs = tmpfile();
        if (!prefs)
            return 77;
        writeSettings(prefs);
        rewind(prefs);
        originalAspect = !originalAspect;
        showTouch = !showTouch;
        readSettings(prefs);
        fclose(prefs);
        if (originalAspect != bool(flags & 1) || showTouch != bool(flags & 2))
            return 78;
        if (preview >= 0) {
            press(VK_ESCAPE);
            if (page != Screen::Paused || frame != frozen)
                return 79;
            press(VK_ESCAPE);
            for (int i = 0; i < preview; ++i) {
                held[VK_RIGHT] = held['X'] = (flags & 4) != 0;
                step();
            }
            if (page != Screen::Game || state() != 2)
                return 80;
        } else if (preview == -2)
            press(VK_ESCAPE);
        else if (preview == -3)
            page = Screen::Paused;
        else if (preview == -4) {
            press(VK_ESCAPE);
            openTitle();
            press(VK_RETURN);
            finishIntro();
            for (int i = 1; i < 254; ++i)
                step();
            if (page != Screen::Game || state() != 0)
                return 83;
        }
        if (argc > 8)
            language = clamp(atoi(argv[8]), 0, 4);
        if (argc > 9)
            resolution = clamp(atoi(argv[9]), 0, 3);
        if (argc > 10) {
            const int units = clamp(atoi(argv[10]), 40, 240);
            SetWindowPos(window, nullptr, 0, 0, units * 16, units * 9, SWP_NOZORDER);
        }
        output();
        drawPage(1);
        endOutput();
        capture();
        prefs = tmpfile();
        if (!prefs)
            return 81;
        fputs("v2 4 0 1 0 1 1 1 2 1 1\n", prefs);
        rewind(prefs);
        readSettings(prefs);
        fclose(prefs);
        return language == 4 && !showTouch && !originalAspect && soundtrack() == Soundtrack::Remastered &&
                       !glGetError()
                   ? 0
                   : 82;
    }
    if (count == -19 && argc > 7) {
        originalAspect = argc > 9 && atoi(argv[9]);
        controls = Controls(clamp(atoi(argv[6]), 0, 3));
        language = argc > 8 ? clamp(atoi(argv[8]), 0, 4) : 0;
        const Screen previews[] = {Screen::Title,    Screen::Select,      Screen::Paused,
                                   Screen::Settings, Screen::ConfirmExit, Screen::Story,
                                   Screen::Over,     Screen::Clear,       Screen::End};
        page = previews[clamp(atoi(argv[7]), 0, 8)];
        confirmYes = hero;
        drawPage(1);
        capture();
        return glGetError() != 0;
    }
    if ((count == -18 || count == -36) && argc > 6) {
        const auto target = count == -36 ? Soundtrack::BigBand : Soundtrack::Remastered;
        volume();
        language = clamp(atoi(argv[6]), 0, 4);
        auto press = [](int key) {
            pressed[key] = true;
            step();
        };
        music(100);
        press(VK_TAB);
        press(VK_UP);
        if (page != Screen::Settings || setting != 10 || soundtrack() != Soundtrack::Original)
            return 52;
        press(target == Soundtrack::BigBand ? VK_LEFT : VK_RIGHT);
        if (soundtrack() != target)
            return 53;
        drawPage(1);
        capture();
        press(VK_ESCAPE);
        press(VK_RIGHT);
        if (page != Screen::Title || soundtrack() != target)
            return 54;
        music(0);
        FILE *prefs = tmpfile();
        if (!prefs)
            return 55;
        writeSettings(prefs);
        rewind(prefs);
        setSoundtrack(Soundtrack::Original);
        readSettings(prefs);
        fclose(prefs);
        if (soundtrack() != target)
            return 56;
        firstGame = !firstGame;
        for (int i = 7; i < argc; i++) {
            if (firstGame)
                firstMusic(argv[i]);
            else
                music(atoi(argv[i]));
        }
        page = Screen::Paused;
        press(VK_TAB);
        press(VK_UP);
        press(target == Soundtrack::BigBand ? VK_RIGHT : VK_LEFT);
        press(VK_ESCAPE);
        if (soundtrack() != Soundtrack::Original || page != Screen::Paused)
            return 57;
        music(0);
        for (int i = 7; i < argc; i++) {
            if (firstGame)
                firstMusic(argv[i]);
            else
                music(atoi(argv[i]));
        }
        music(0);
        press(VK_TAB);
        press(VK_UP);
        for (auto expected : {Soundtrack::Remastered, Soundtrack::BigBand, Soundtrack::Original}) {
            press(VK_RIGHT);
            if (soundtrack() != expected)
                return 58;
        }
        return glGetError() != 0;
    }
    if (count == -17) {
        start(stage, hero);
        for (int i = 0; i < 45; i++)
            tick();
        testClearMatrix();
        return 0;
    }
    if (count == -15) {
        int total = testSpriteEdges();
        fprintf(stderr, "sprites %d\n", total);
        return total <= 0 || glGetError() != 0;
    }
    if (count == -42 && argc > 7) {
        int w = clamp(atoi(argv[6]), 320, 4096), h = clamp(atoi(argv[7]), 240, 2160);
        SetWindowPos(window, nullptr, 0, 0, w, h, SWP_NOZORDER);
        start(stage, hero);
        for (int i = 0; i < 75; ++i)
            tick();
        // Exercise the original two-line key prompt in both HUDs.
        M(play + (firstGame ? 0x1dc : 0x688)) = 4;
        M(play + (firstGame ? 0x1d8 : 0x684)) = 16;
        tick();
        presentFrame(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -16 && argc > 7) {
        start(stage, hero);
        limitedFX = atoi(argv[7]) != 0;
        for (int i = 0; i < 50; i++)
            tick();
        testImpact(atoi(argv[6]));
        for (int i = 0; i < 3; i++)
            tick();
        presentFrame(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -13) {
        language = argc > 6 ? clamp(atoi(argv[6]), 0, 4) : 0;
        controls = Controls::Xbox;
        auto press = [](int code) {
            pressed[code] = true;
            step();
        };
        begin();
        for (int i = 0; i < 48; i++)
            step();
        press(ControllerBack);
        press(VK_TAB);
        if (page != Screen::Game)
            return 40;
        press(VK_RETURN);
        if (page != Screen::Paused)
            return 41;
        U frozen = frame;
        press(ControllerBack);
        if (page != Screen::ConfirmExit || confirmYes)
            return 42;
        drawPage(1);
        capture();
        press('Z');
        if (page != Screen::Paused)
            return 43;
        press(ControllerBack);
        press(VK_LEFT);
        press(ControllerBack);
        if (page != Screen::Paused || frame != frozen)
            return 44;
        press(VK_ESCAPE);
        if (page != Screen::Game)
            return 45;
        press(VK_RETURN);
        press(ControllerBack);
        if (confirmYes)
            return 46;
        press(VK_LEFT);
        press('Z');
        return page == Screen::OriginalTitle && !glGetError() ? 0 : 47;
    }
    if (count == -14) {
        start(stage, hero);
        for (int i = 0; i < 46; i++)
            tick();
        if (!testStageClear())
            return 48;
        const int source = stage;
        testNearDoor();
        page = Screen::Game;
        held['Z'] = pressed['Z'] = true;
        step();
        for (int i = 0; i < 550 && state() == 5; ++i)
            step();
        if (page != Screen::Game || state() != 0 || stageNumber() != source + 1)
            return 49;
        for (int i = 0; i < (argc > 6 ? atoi(argv[6]) : 270); i++)
            step();
        held['Z'] = false;
        if (state() != 0 || (!firstGame && !mapView.x))
            return 50;
        drawPage(1);
        capture();
        pressed['Z'] = true;
        step();
        for (int i = 0; i < 75; i++)
            step();
        return page == Screen::Game && state() == 2 && !glGetError() ? 0 : 51;
    }
    if (count == -3 || count == -12 || count == -20 || count == -21 || count == -38) {
        volume();
        auto key = [](int code) {
            events(window, WM_KEYDOWN, code, 0);
            events(window, WM_KEYUP, code, 0);
            step();
        };
        if (count == -38 && !firstGame && argc > 8) {
            // Use different stage limits for the two existing save profiles.
            FILE *legacy = tmpfile();
            if (!legacy)
                return 150;
            fputs("v4 1 0 1 0 1 0 1 2 2 0 0\n2 2 1\n2 2 1\n336 252\n412 252\n412 175\n422 60\n38 206\n", legacy);
            rewind(legacy);
            preferredModeII = 1;
            readSettings(legacy);
            fclose(legacy);
            if (preferredModeII || mode || soundtrack() != Soundtrack::BigBand || resolution != 2)
                return 151;
            const int chosen = hero;
            language = clamp(atoi(argv[6]), 0, 4);
            controls = Controls(clamp(atoi(argv[7]), 0, 3));
            originalAspect = atoi(argv[8]) != 0;
            const int previousMode = controls == Controls::Keyboard ? 'Q' : VK_PRIOR;
            const int nextMode = controls == Controls::Keyboard ? 'E' : VK_NEXT;
            openTitle();
            key(VK_UP);
            if (stage != 5 || mode || stageLimit() != 6)
                return 140;
            key(nextMode);
            if (hero != chosen || stage != 1 || mode != 1 || stageLimit() != 2 || profile() != 3)
                return 141;
            key(previousMode);
            if (hero != chosen || mode || preferredModeII || stageLimit() != 6)
                return 142;
            key(nextMode);
            key(VK_ESCAPE);
            key(VK_ESCAPE);
            key(VK_LEFT);
            if (!firstGame || mode || profile() || preferredModeII != 1)
                return 143;
            FILE *prefs = tmpfile();
            if (!prefs)
                return 144;
            writeSettings(prefs);
            rewind(prefs);
            preferredModeII = 0;
            readSettings(prefs);
            fclose(prefs);
            key(VK_RIGHT);
            if (firstGame || mode != 1 || stageLimit() != 2)
                return 145;
            openTitle();
            if (chosen)
                key(VK_RIGHT);
            key('X');
            key(VK_RIGHT);
            key(VK_ESCAPE);
            if (mode != 2 || preferredModeII != 1)
                return 146;
            key(previousMode); // Previous mode from Boxers is Classic.
            if (page != Screen::Select || hero != chosen || mode != 1 || stage)
                return 147;
            drawPage(1);
            capture();
            key(VK_RETURN);
            if (page != Screen::Game || state() != 0 || M(play + 0x80) != 1)
                return 148;
            key('Z');
            for (int i = 0; i < 120 && state() != 2; ++i)
                step();
            return state() == 2 && M(M(play + 0x21ac) + 0x26c) == 1 && !glGetError() ? 0 : 149;
        }
        if (count == -21 && argc > 8) {
            const int action = atoi(argv[6]), limit = stageLimit(), selectedHero = hero;
            if ((limit < 2 && action != 4) || action < 0 || action > 4)
                return 66;
            language = clamp(atoi(argv[7]), 0, 4);
            controls = Controls(clamp(atoi(argv[8]), 0, 3));
            const int target = stage;
            stage = 0;
            openTitle();
            key(VK_UP);
            if (page != Screen::Select || stage != limit - 1)
                return 67;
            if (action == 4) {
                if (argc > 9) {
                    originalAspect = atoi(argv[9]) != 0;
                    key(VK_DOWN);
                    if (stage != 0 || target >= limit)
                        return 137;
                    for (int i = 0; i < target; ++i)
                        key(VK_DOWN);
                    key(VK_RIGHT);
                    if (stage != target || hero == selectedHero)
                        return 138;
                    key(VK_LEFT);
                    if (stage != target || hero != selectedHero || stageLimit() != limit)
                        return 139;
                }
                drawPage(1);
                capture();
                return glGetError() != 0;
            }
            if (controls == Controls::Keyboard)
                key('N');
            else {
                padState['C'] = pressed['C'] = true;
                step();
                padState['C'] = false;
            }
            if (page != Screen::ConfirmNew || confirmYes || resetFailed || stageLimit() != limit)
                return 68;
            drawPage(1);
            capture();
            if (action)
                key(VK_LEFT);
            key(action == 1 ? ControllerBack : 'Z');
            if (action == 3) {
                if (page != Screen::ConfirmNew || !resetFailed || confirmYes)
                    return 69;
                drawPage(1);
                capture();
                key(VK_ESCAPE);
            }
            if (action != 2)
                return page == Screen::Select && stage == limit - 1 && stageLimit() == limit &&
                               hero == selectedHero && !glGetError()
                           ? 0
                           : 70;
            finishIntro();
            if (page != Screen::Game || state() != 0 || stage != 0 || hero != selectedHero ||
                stageLimit() != 1 || lives() != 3)
                return 71;
            for (int i = 0; i < 50; ++i)
                step();
            if (state() != 0)
                return 72;
            key('Z');
            for (int i = 0; i < 75 && state() != 2; ++i)
                step();
            return page == Screen::Game && state() == 2 && stage == 0 && lives() == 3 && !glGetError() ? 0
                                                                                                       : 73;
        }
        if (count == -20) {
            const int target = stage, limit = stageLimit();
            if (target >= limit)
                return 60;
            stage = 0;
            openTitle();
            for (int i = 0; i < target; ++i)
                key(VK_DOWN);
            if (page != Screen::Select || stage != target)
                return 61;
            const int confirm = argc > 6 ? atoi(argv[6]) : 'Z';
            if (confirm != 'Z' && confirm != VK_RETURN && confirm != VK_SPACE)
                return 74;
            held[confirm] = pressed[confirm] = true;
            step();
            finishIntro();
            if (page != Screen::Game || state() != 0 || stage != target || lives() != 3)
                return 62;
            const U x = firstGame ? M(play + 0x5510 + 4 * M(play + 0x5548)) : mapView.x;
            int ticks = target == 0 ? 0 : 1;
            while (state() == 0 && ticks < 500) {
                if (ticks == 30)
                    held[confirm] = false;
                if (ticks == 254) {
                    drawPage(1);
                    capture();
                }
                step();
                ++ticks;
            }
            fprintf(stderr, "entry %d %u %d limit %d\n", target + 1, x, ticks, limit);
            if (ticks <= 254 || ticks >= 500)
                return 63;
            for (int i = 0; i < 75 && state() != 2; ++i)
                step();
            return page == Screen::Game && state() == 2 && stage == target && lives() == 3 &&
                           stageLimit() == limit && !glGetError()
                       ? 0
                       : 64;
        }
        if (count == -12) {
            const int target = stage, limit = stageLimit();
            stage = 0;
            openTitle();
            key(VK_UP);
            if (stage != limit - 1 || page != Screen::Select)
                return 32;
            drawPage(1);
            capture();
            key(VK_DOWN);
            if (stage != 0 || target >= limit)
                return 33;
            for (int i = 0; i < target; ++i)
                key(VK_DOWN);
            key(VK_RETURN);
            finishIntro();
            if (page != Screen::Game || state() != 0)
                return 65;
            key('Z');
            for (int i = 0; i < 100 && state() != 2; ++i)
                step();
            if (stage != target || state() != 2 || stageLimit() != limit)
                return 34;
            if (argc > 6 && atoi(argv[6]) && !testStageClear())
                return 35;
            fprintf(stderr, "limit %d -> %d, stage %d, hero %d\n", limit, stageLimit(), stage + 1, hero);
            return glGetError() != 0;
        }
        SetWindowPos(window, nullptr, 0, 0, 1280, 720, SWP_NOZORDER);
        step();
        openTitle();
        key(VK_RIGHT);
        key(VK_UP);
        key(VK_RETURN);
        finishIntro();
        if (page != Screen::Game || hero != 1 || stage != 0 || state() != 0)
            return 5;
        key('Z');
        for (int i = 0; i < 80 && state() != 2; ++i)
            step();
        key(VK_ESCAPE);
        if (page != Screen::Paused)
            return 6;
        key('R');
        if (page != Screen::Game || frame != 1)
            return 7;
        key(VK_ESCAPE);
        key('Q');
        key(VK_LEFT);
        key(VK_RETURN);
        if (page != Screen::OriginalTitle)
            return 8;
        key(VK_RETURN);
        key(VK_RETURN);
        key(VK_DOWN);
        key(VK_RETURN);
        finishIntro();
        key('Z');
        for (int i = 0; i < 45; i++)
            step();
        if (state() != 2)
            return 9;
        // Call the original stage-clear handler instead of forcing the state flag.
        for (int i = 1; i < 6; ++i) {
            if (stageLimit() != i || !testStageClear() || stageLimit() != i + 1)
                return 36;
            testNearDoor();
            if (state() != 5)
                return 10;
            for (int j = 0; j < 600 && state() == 5; ++j)
                step();
            if (state() != 0)
                return 10;
            int mapTicks = 0;
            U checkpoint = firstGame ? M(play + 0x5510 + 4 * M(play + 0x5548)) : mapView.x;
            const int checkpointY = mapView.y;
            for (int j = 0; j < 500 && (state() != 2 || stage != i); j++) {
                if (state() == 0)
                    ++mapTicks;
                step();
            }
            fprintf(stderr, "map %d %u %d\n", i + 1, checkpoint, mapTicks);
            if (!firstGame)
                fprintf(stderr, "icon %d %d %d %d\n", i + 1, checkpointY, mapView.dx, mapView.dy);
            fprintf(stderr, "stage %d state %d\n", stage, state());
            if (stage != i || state() != 2)
                return 11;
        }
        drawPage(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -4 || count == -5 || count == -11) {
        language = argc > 6 ? clamp(atoi(argv[6]), 0, 4) : 0;
        menu(count == -4 ? Screen::Settings : count == -11 ? Screen::End : Screen::Story, stage, hero, false);
        capture();
        return glGetError() != 0;
    }
    if (count == -6) {
        step();
        pressed[VK_RIGHT] = true;
        bool was = firstGame;
        step();
        if (firstGame == was)
            return 21;
        pressed[VK_TAB] = true;
        step();
        if (page != Screen::Settings)
            return 22;
        pressed[VK_RIGHT] = true;
        step();
        if (language != 2)
            return 23;
        pressed[VK_ESCAPE] = true;
        step();
        if (page != Screen::Title)
            return 24;
        openTitle();
        pressed[VK_RETURN] = true;
        step();
        finishIntro();
        finishIntro();
        pressed['Z'] = true;
        step();
        for (int i = 0; i < 65; i++)
            step();
        drawPage(1);
        if (page != Screen::Game || state() != 2)
            return 25;
        for (int key : {VK_ESCAPE, int('Q'), VK_LEFT, VK_RETURN, VK_ESCAPE, VK_LEFT}) {
            pressed[key] = true;
            step();
        }
        openTitle();
        pressed[VK_RETURN] = true;
        step();
        finishIntro();
        pressed['Z'] = true;
        step();
        for (int i = 0; i < 65; i++)
            step();
        if (firstGame != was || page != Screen::Game || state() != 2)
            return 31;
        drawPage(1);
        capture();
        return glGetError() != 0;
    }
    if (count == -8) {
        resolution = argc > 6 ? atoi(argv[6]) : 3;
        if (resolution < 1 || resolution > 3)
            return 27;
        start(stage, hero);
        keys[VK_RIGHT] = true;
        for (int i = 0; i < 75; i++)
            tick();
        output();
        if (!resolution || outputW != widths[resolution])
            return 28;
        presentFrame(.5f);
        GLint viewport[4];
        glGetIntegerv(GL_VIEWPORT, viewport);
        fprintf(stderr, "viewport %d x %d dispatch %d x %d\n", viewport[2], viewport[3], outputW, outputH);
        if (viewport[2] != outputW || viewport[3] != outputH)
            return 29;
        endOutput();
        capture();
        closeOutput();
        return glGetError() != 0;
    }
    if (count == -9) {
        start(stage, hero);
        keys[VK_RIGHT] = true;
        for (int i = 0; i < 56; ++i)
            tick();
        presentFrame(argc > 6 ? atoi(argv[6]) / 100.f : .5f);
        capture();
        return glGetError() != 0;
    }
    if (count == -7) {
        start(stage, hero);
        keys[VK_RIGHT] = true;
        int fps = argc > 6 ? atoi(argv[6]) : 144;
        if (fps < 30 || fps > 500)
            return 26;
        int steps = 0;
        auto t = chrono::steady_clock::now();
        for (int i = 0; i < fps * 5; i++) {
            int target = i * 18 / fps + 1;
            while (steps < target) {
                tick();
                ++steps;
            }
            presentFrame(float(i * 18 % fps) / fps);
            if (i % 30 == 0)
                glFinish();
        }
        glFinish();
        fprintf(stderr, "%d fps, %d ticks, x=%d, elapsed %.3fs\n", fps, steps,
                M(M(play + (firstGame ? 0x22a0 : 0x21ac)) + 4),
                chrono::duration<double>(chrono::steady_clock::now() - t).count());
        capture();
        return glGetError() || steps != 90;
    }
    if (count <= 0) {
        if (count == -1 && argc > 6)
            SetWindowPos(window, nullptr, 0, 0, 2560, 1440, SWP_NOZORDER);
        menu(count == -1 ? Screen::Select : count == -2 ? Screen::Paused : Screen::Title, stage, hero, false);
        capture();
        return glGetError() != 0;
    }
    menu(Screen::Title, stage, hero, false);
    if (argc > 7)
        resolution = clamp(atoi(argv[7]), 0, 3);
    start(stage, hero);
    int x0 = 0, x = 0, y = 0, prev = -1;
    bool moved = false;
    for (int i = 0; i < count; i++) {
        keys[VK_RIGHT] = i > 40;
        keys['X'] = i > 44;
        keys['Z'] = i % 30 == 0 || i % 30 == 7;
        if (argc > 6) {
            limitedFX = atoi(argv[6]) != 0;
            keys[VK_RIGHT] = firstGame && i > 35;
            keys['X'] = i >= 60 && (i + 1) % 5 != 1;
            keys['Z'] = false;
        }
        tick();
        if (resolution && i + 1 == count)
            output();
        presentFrame(1);
        if (resolution && i + 1 == count)
            endOutput();
        U player = M(play + (firstGame ? 0x22a0 : 0x21ac));
        x = M(player + 4);
        y = M(player + 8);
        if (i == 40)
            x0 = x;
        if (i > 40 && x > x0 + 40 && state() == 2)
            moved = true;
        if (prev != int(state()) || i + 1 == count)
            fprintf(stderr, "tick %d state %u xy %d %d lives %u\n", i, state(), x, y, lives());
        prev = state();
        if (state() == 0)
            menu(Screen::Map, stage, hero, false);
        if (state() == 4) {
            // The first frame is empty. Allow the letter animation to play.
            for (int t = 0; t < 45; ++t)
                tick();
            presentFrame(1);
            menu(Screen::Overlay, stage, hero, false);
            break;
        }
        if (glGetError())
            return 3;
    }
    capture();
    closeOutput();
    return argc <= 6 && count >= 100 && !moved ? 4 : 0;
}
} // namespace

void region(int x, int y, int w, int h, Hit type, int id, int key) {
    regions.push_back({x, y, w, h, type, id, key});
}

UpgradeMenu upgradeMenu() {
    // At the title, the last highlighted hero is not a character selection.
    // Show both preferences here without adding the other weapon to gameplay.
    const bool both = extrasParent == Screen::TitleMenu;
    return {extrasParent == Screen::Paused, both, both ? upgrades | weaponChoices : upgrades};
}

int main(int argc, char **argv) {
    wchar_t path[32768];
    test = argc > 1 && string(argv[1]) == "--test";
    if (test && argc > 2 &&
        (atoi(argv[2]) == -51 || atoi(argv[2]) == -48 || atoi(argv[2]) == -32 || atoi(argv[2]) == -12 || atoi(argv[2]) == -20 || atoi(argv[2]) == -21 ||
         atoi(argv[2]) == -38 || atoi(argv[2]) == -31)) {
        if (!GetCurrentDirectoryW(32768, path))
            return 37;
        loadProgress(path);
    }
    GetModuleFileNameW(nullptr, path, 32768);
    *wcsrchr(path, L'\\') = 0;
    SetCurrentDirectoryW(path);
    if (!test)
        loadProgress(path);
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *p) -> LONG {
        fail((uintptr_t)p->ExceptionRecord->ExceptionAddress);
        return 1;
    });
    openWindow();
    if (test && (argc < 3 || atoi(argv[2]) != -10))
        return check(argc, argv);
    if (test) {
        // Exercise the real frame scheduler with a hidden, silent WGL window.
        firstGame = argc > 5 && atoi(argv[5]) == 1;
        resolution = argc > 3 ? clamp(atoi(argv[3]), 0, 3) : 0;
        cadence = argc > 4 ? clamp(atoi(argv[4]), 0, 3) : 0;
        vsync = cadence == 0;
        applySync();
        volume();
        begin();
        for (int i = 0; i < 45; ++i)
            step();
        held[VK_RIGHT] = held['X'] = true;
        output();
        drawPage(1);
        endOutput();
        SwapBuffers(dc);
    } else
        music(100);
    using namespace chrono;
    timeBeginPeriod(1);
    auto previous = steady_clock::now();
    auto deadline = previous;
    const auto started = previous;
    int samples = 0;
    U initialFrame = frame;
    constexpr double tickTime = 1.0 / 18.0;
    double elapsed = tickTime;
    while (!quit) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (quit)
            break;
        if (IsIconic(window)) {
            WaitMessage();
            previous = steady_clock::now();
            continue;
        }
        auto now = steady_clock::now();
        if (now < deadline) {
            auto remain = duration_cast<microseconds>(deadline - now).count();
            if (remain > 1500)
                MsgWaitForMultipleObjects(0, nullptr, FALSE, DWORD((remain - 500) / 1000), QS_ALLINPUT);
            else if (remain > 400)
                Sleep(0);
            else
                YieldProcessor();
            continue;
        }
        double dt = clamp(duration<double>(now - previous).count(), 0., .20);
        previous = now;
        if (test && duration<double>(now - started).count() >= 3) {
            double seconds = duration<double>(now - started).count();
            fprintf(stderr, "%.2f fps, %u ticks in %.3f s, monitor %d Hz, sync %d, WGL %d, internal %dx%d\n",
                    samples / seconds, frame - initialFrame, seconds, monitorHz, vsync, swapSupported,
                    outputW, outputH);
            if (glGetError() || frame - initialFrame < 53 || frame - initialFrame > 55)
                return 30;
            break;
        }
        if ((page == Screen::Story || page == Screen::End) && focused)
            scrollText = min(storyScrollLimit(page == Screen::End), scrollText + float(dt * 14));
        samplePad();
        updateAudio();
        elapsed += dt;
        while (elapsed >= tickTime) {
            step();
            elapsed -= tickTime;
        }
        output();
        drawPage(focused || test ? float(elapsed / tickTime) : 1.f);
        endOutput();
        SwapBuffers(dc);
        if (test)
            ++samples;
        // Keep a software deadline if a driver ignores the requested swap interval.
        // Leave headroom for the hardware wait when the desktop reports 143 instead of 144.
        const int cap[] = {monitorHz, 60, 120, 144};
        double hz = focused ? (vsync && swapSupported ? monitorHz + 1.0 : cap[cadence]) : 20;
        auto period = duration_cast<steady_clock::duration>(duration<double>(1. / hz));
        deadline += period;
        if (deadline < now - period || deadline > now + period * 2)
            deadline = now + period;
    }
    savePrefs();
    closeOutput();
    closeControllers();
    timeEndPeriod(1);
    shutdownAudio();
    auto rc = wglGetCurrentContext();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(rc);
    ReleaseDC(window, dc);
    DestroyWindow(window);
}
