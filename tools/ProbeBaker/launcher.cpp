#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

static int launch() {
    wchar_t path[32768];
    DWORD n = GetModuleFileNameW(nullptr, path, 32768);
    if (!n || n >= 32768) return 2;
    const std::wstring dir(path, std::wstring(path,n).find_last_of(L'\\')+1);
#ifdef BAKER_GUI
    const auto exe = dir + L"runtime\\pythonw.exe";
    const auto script = dir + L"app\\gui.py";
#else
    const auto exe = dir + L"runtime\\python.exe";
    const auto script = dir + L"app\\bake.py";
#endif
    auto tail = GetCommandLineW();
    bool quoted = false;
    while (*tail && (quoted || (*tail != ' ' && *tail != '\t'))) {
        if (*tail == '"') quoted = !quoted;
        ++tail;
    }
    auto cmd = L"\"" + exe + L"\" -B -u -X utf8 \"" + script + L"\"" + tail;
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION proc{};
    if (!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&info,&proc)) {
        MessageBoxW(nullptr,L"Extract the entire baker archive before starting.",L"LU Probe Baker",MB_ICONERROR);
        return 2;
    }
    CloseHandle(proc.hThread);
    WaitForSingleObject(proc.hProcess,INFINITE);
    DWORD status=2;
    GetExitCodeProcess(proc.hProcess,&status);
    CloseHandle(proc.hProcess);
    return status;
}
#ifdef BAKER_GUI
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) { return launch(); }
#else
int wmain() { return launch(); }
#endif
