#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include "controllers.h"

constexpr int PadLT = 0xc5, PadRT = 0xc6, PadLS = 0xc7, PadRS = 0xc8;
constexpr int buttons[] = {'Z', 'X', 'C', VK_RETURN, VK_PRIOR, VK_NEXT, ControllerBack, PadLT, PadRT, PadLS, PadRS};
Bindings bindings;
int bindRow = 0;
bool bindPad = false, capturing = false;

bool bindable(int code, bool gamepad) {
    if (gamepad)
        return std::find(std::begin(buttons), std::end(buttons), code) != std::end(buttons);
    return (code >= 'A' && code <= 'Z' && code != 'M') || (code >= '0' && code <= '9') ||
           (code >= VK_NUMPAD0 && code <= VK_DIVIDE) || (code >= VK_SPACE && code <= VK_DOWN) ||
           code == VK_SHIFT || code == VK_CONTROL || code == VK_RETURN || code == VK_BACK ||
           code == VK_INSERT || code == VK_DELETE || (code >= VK_F1 && code <= VK_F10);
}

bool Bindings::assign(int row, bool gamepad, int code) {
    if (!bindable(code, gamepad)) return false;
    auto replace = [&](auto &map) {
        if (unsigned(row) >= map.size()) return false;
        auto it = std::find(map.begin(), map.end(), code);
        if (it != map.end()) *it = map[row];
        map[row] = code;
        return true;
    };
    return gamepad ? replace(pad) : replace(keyboard);
}

int Bindings::action(int code, bool gamepad) const {
    constexpr int actions[] = {'Z', 'X', 'C', VK_RETURN, VK_PRIOR, VK_NEXT, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN};
    const auto *map = gamepad ? pad.data() : keyboard.data();
    for (size_t i = 0; i < (gamepad ? pad.size() : keyboard.size()); ++i)
        if (code == map[i]) return actions[i];
    if (code >= VK_LEFT && code <= VK_DOWN) return code;
    if (!gamepad && code == VK_SPACE && keyboard[0] == 'Z') return 'Z';
    if (!gamepad && code == 'P' && keyboard[3] == VK_RETURN) return VK_RETURN;
    return bindable(code, gamepad) ? 0 : code;
}

std::string bindingName(int code, Controls family) {
    if (family != Controls::Keyboard) {
        static const char *names[][11] = {
            {"A","X","Y","Menu","LB","RB","B","LT","RT","LS","RS"},
            {"Cross","Square","Triangle","Options","L1","R1","Circle","L2","R2","L3","R3"},
            {"B","Y","X","+","L","R","A","ZL","ZR","LS","RS"}};
        for (size_t i = 0; i < std::size(buttons); ++i)
            if (code == buttons[i]) return names[int(family) - 1][i];
        return "?";
    }
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) return std::string(1, char(code));
    if (code >= VK_F1 && code <= VK_F10) return "F" + std::to_string(code - VK_F1 + 1);
    if (code >= VK_NUMPAD0 && code <= VK_DIVIDE) {
        static const char *numbers[] = {"0","1","2","3","4","5","6","7","8","9","×","+",",","-",".","/"};
        return std::string("Num ") + numbers[code - VK_NUMPAD0];
    }
    if (code >= VK_SPACE && code <= VK_DOWN) {
        static const char *nav[] = {"Space","PgUp","PgDn","End","Home","Left","Up","Right","Down"};
        return nav[code - VK_SPACE];
    }
    switch (code) {
    case VK_SHIFT: return "Shift";
    case VK_CONTROL: return "Ctrl";
    case VK_RETURN: return "Enter";
    case VK_BACK: return "Backspace";
    case VK_INSERT: return "Ins";
    case VK_DELETE: return "Del";
    default: return "?";
    }
}

namespace {
HWND owner{};
SDL_Gamepad *pad{};
bool ready{};

void findController() {
    if (pad && SDL_GamepadConnected(pad))
        return;
    if (pad)
        SDL_CloseGamepad(pad);
    pad = nullptr;
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count && !pad; ++i)
        pad = SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}
} // namespace

void initControllers(void *hwnd) {
    owner = static_cast<HWND>(hwnd);
    if (ready)
        return;
    // Keep Win32 in charge of the window, keyboard, and message loop.
    SDL_SetHint(SDL_HINT_HIDAPI_LIBUSB, "1");
    SDL_SetHint(SDL_HINT_HIDAPI_LIBUSB_WHITELIST, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH2, "1");
    ready = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    if (ready) {
        SDL_SetGamepadEventsEnabled(false);
        SDL_SetJoystickEventsEnabled(false);
        findController();
    }
}

bool pollController(bool now[256]) {
    std::fill_n(now, 256, false);
    if (!ready)
        return false;
    SDL_UpdateGamepads();
    findController();
    // Hotplug and update-complete events can still be queued in SDL 3.4.
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    if (!pad)
        return false;
    if (owner && GetForegroundWindow() != owner)
        return true;

    auto down = [](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
    constexpr int deadZone = 16000;
    now[VK_LEFT] = down(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -deadZone;
    now[VK_RIGHT] = down(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > deadZone;
    now[VK_UP] = down(SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -deadZone;
    now[VK_DOWN] = down(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > deadZone;
    now['Z'] = down(SDL_GAMEPAD_BUTTON_SOUTH);
    now['X'] = down(SDL_GAMEPAD_BUTTON_WEST);
    now['C'] = down(SDL_GAMEPAD_BUTTON_NORTH);
    now[ControllerBack] = down(SDL_GAMEPAD_BUTTON_EAST);
    now[VK_RETURN] = down(SDL_GAMEPAD_BUTTON_START);
    now[VK_TAB] = down(SDL_GAMEPAD_BUTTON_BACK);
    now[VK_PRIOR] = down(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    now[VK_NEXT] = down(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    now[PadLT] = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > deadZone;
    now[PadRT] = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > deadZone;
    now[PadLS] = down(SDL_GAMEPAD_BUTTON_LEFT_STICK);
    now[PadRS] = down(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    return true;
}

void rumbleController(unsigned milliseconds) {
    if (pad && (!milliseconds || !owner || GetForegroundWindow() == owner)) {
        SDL_RumbleGamepad(pad, milliseconds ? 0x9000 : 0, milliseconds ? 0x4800 : 0, milliseconds);
    }
}

const char *controllerName() {
    const char *name = pad ? SDL_GetGamepadName(pad) : nullptr;
    return name ? name : "";
}

void closeControllers() {
    if (pad)
        SDL_CloseGamepad(pad);
    pad = nullptr;
    if (ready)
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    ready = false;
    owner = nullptr;
}
Controls controllerFamily() {
    if (!pad)
        return Controls::Keyboard;
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return Controls::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return Controls::Nintendo;
    default:
        switch (SDL_GetGamepadVendor(pad)) {
        case 0x057e:
            return Controls::Nintendo;
        case 0x054c:
            return Controls::PlayStation;
        default:
            return Controls::Xbox;
        }
    }
}
