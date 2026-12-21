#pragma once
// Separate the east button from keyboard Escape, even with both devices connected.
constexpr int ControllerBack = 0xc4; // VK_GAMEPAD_B

void initControllers(void *hwnd);
// Writes a separate input snapshot, even on disconnect. True if a pad is open.
bool pollController(bool now[256]);
const char *controllerName();
void closeControllers();
void rumbleController(unsigned milliseconds);
enum class Controls { Keyboard, Xbox, PlayStation, Nintendo };
Controls controllerFamily();
