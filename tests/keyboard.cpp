// Only linked into the test DLL. Never send real input to the desktop.
#include "../src/keyboard.h"
#include <windows.h>

static bool focused, control;
static int held;
extern "C" __declspec(dllexport) void SetTestKeys(bool active, bool ctrl, int key) {
    focused=active;
    control=ctrl;
    held=key;
}

bool lu::gameFocused() { return focused; }
bool lu::keyDown(int key) { return key==VK_CONTROL ? control : key==held; }
