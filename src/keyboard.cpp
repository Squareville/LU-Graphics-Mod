#include "keyboard.h"
#include <windows.h>

namespace lu {
bool gameFocused() {
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    return pid==GetCurrentProcessId();
}

bool keyDown(int key) {
    return (GetAsyncKeyState(key)&0x8000)!=0;
}
}
