#pragma once
#include <array>
#include <string>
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

// Logical action order: jump, attack, magic, pause, weapon -/+, left, right, up, down.
struct Bindings {
    std::array<int, 10> keyboard{'Z', 'X', 'C', 13, 33, 34, 'A', 'D', 'W', 'S'};
    std::array<int, 6> pad{'Z', 'X', 'C', 13, 33, 34};
    int action(int code, bool gamepad) const;
    bool assign(int row, bool gamepad, int code);
};
extern Bindings bindings;
extern int bindRow;
extern bool bindPad, capturing;
bool bindable(int code, bool gamepad);
std::string bindingName(int code, Controls family);
