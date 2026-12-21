#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include "controllers.h"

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
