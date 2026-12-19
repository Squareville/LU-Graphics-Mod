#pragma once
#include "mod_paths.h"

namespace lu {
// Both DLLs read the same switches at startup, regardless of loader order.
struct SceneFeatures {
    bool lights, shadows, probes, hotkeys, capture, objects;
    UINT shadowView;

    bool needsCompanion() const {
        return lights || shadows || probes || hotkeys || capture || objects || shadowView==1;
    }
};

inline SceneFeatures sceneFeatures(const wchar_t* path,const wchar_t* debug) {
    auto flag=[](const wchar_t* file,const wchar_t* section,const wchar_t* name,bool fallback=false) {
        return GetPrivateProfileIntW(section,name,fallback,file)==1;
    };
    auto view=GetPrivateProfileIntW(L"Debug",L"Shadows",0,debug);
    return {flag(path,L"Lights",L"Enabled",true),flag(path,L"Shadows",L"Enabled"),
            flag(path,L"PBR",L"Enabled"),flag(debug,L"Debug",L"Hotkeys"),
            flag(debug,L"Logging",L"Capture"),flag(debug,L"Logging",L"LogObjects"),
            view<=3 ? view : 0u};
}
} // namespace lu
