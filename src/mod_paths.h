#pragma once
#include <windows.h>
#include <cwchar>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace lu {
// Lucurate changes the working directory while loading mods. Resolve from
// the calling DLL, including before Lucurate starts or when it is absent.
inline wchar_t* settingsPath(wchar_t (&path)[MAX_PATH], bool companion=false) {
    auto n=GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase),path,MAX_PATH);
    if (!n || n>=MAX_PATH) return nullptr;
    auto name=wcsrchr(path,L'\\');
    auto relative=companion ? L"Graphics.ini" : L"mods\\LUGraphics\\Graphics.ini";
    if (!name) return nullptr;
    ++name;
    if (wcslen(relative)>=static_cast<size_t>(MAX_PATH-(name-path))) return nullptr;
    wcscpy_s(name,MAX_PATH-(name-path),relative);
    return wcsrchr(path,L'\\')+1;
}

inline bool debugPath(wchar_t (&path)[MAX_PATH], bool companion=false) {
    auto name=settingsPath(path,companion);
    return name && !wcscpy_s(name,MAX_PATH-(name-path),L"Debug.ini");
}

// Replace the settings filename with a diagnostic directory and leave
// enough room for the capture prefix, process ID and tick count.
inline wchar_t* logsPath(wchar_t (&path)[MAX_PATH], wchar_t* name) {
    constexpr wchar_t longest[]=L"Logs\\LU-targets-4294967295-18446744073709551615.csv";
    if (!name || name-path+static_cast<int>(sizeof longest/sizeof *longest)>MAX_PATH) return nullptr;
    wcscpy_s(name,MAX_PATH-(name-path),L"Logs");
    if (!CreateDirectoryW(path,nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return nullptr;
    wcscat_s(path,L"\\");
    return path+wcslen(path);
}
}
