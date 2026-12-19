#pragma once
#include "client_hook.h"
#include "probe_pack.h"
#include "../shared/mod_paths.h"
#include <cstdio>
#include <share.h>
#include <algorithm>
#include "shader_cache.h"
#include "geometry.h"
#include <cstring>

#include "environment_probe.h"

// Select one baked cube before rendering. Only the author build drives a camera.
namespace lu::face {
using Run=unsigned (__fastcall*)(BYTE*,void*,float,float);
static Run original;
static thread_local IDirect3DDevice9* device;
static thread_local bool enabled;
static thread_local unsigned draws;
static FILE* logFile;


#ifdef LU_PROBE_BAKER
#include "../tools/ProbeBaker/client/capture.inl"
static inline bool capturing() {return counts!=nullptr;}
#else
static inline bool capturing() {return false;}
static constexpr bool skipDraw(D3DPRIMITIVETYPE=D3DPT_POINTLIST, UINT=0, UINT=0) {return false;}
#endif
static void suspend() {
#ifdef LU_PROBE_BAKER
    counts=nullptr;
    gameplay={};
    if (bake.running) complete("capture interrupted");
#endif
    probe::cache={};
}

static unsigned __fastcall run(BYTE* owner,void*,float time,float dt) {
    if (enabled && device) {
#ifdef LU_PROBE_BAKER
        return bakeFrame(owner,time,dt);
#else
        try {
            auto scene=environment::snapshot();
            if (frontendActive()==1) scene={};
            const bool changed=logFile && (scene.world!=probe::cache.world || scene.section()!=probe::cache.selected);
            probe::selectPacked(device,scene);
            if (changed) fprintf(logFile,"section %ls %s\n",probe::cache.selected.c_str(),
                                 probe::cache.current?"loaded":"no cube");
        } catch (const std::bad_alloc&) { probe::cache={}; }
#endif
    }
    return original(owner,nullptr,time,dt);
}
static void install(bool requested) {
    if (!requested) return;
    auto base=clientBase();
    if (!base) return;
    wchar_t path[MAX_PATH];
#ifdef LU_PROBE_BAKER
    constexpr auto option=L"CaptureFace";
#else
    constexpr auto option=L"LogEnvironment";
#endif
    if (debugPath(path) && GetPrivateProfileIntW(L"Logging",option,0,path)==1) {
        auto name=logsPath(path,wcsrchr(path,L'\\')+1);
        if (name) {
            swprintf_s(name,MAX_PATH-(name-path),L"face-%lu.log",GetCurrentProcessId());
            logFile=_wfsopen(path,L"w",_SH_DENYWR);
            if (logFile) setvbuf(logFile,nullptr,_IONBF,0);
        }
    }
    bool ok=replaceSlot(base,0x116af34,0xcdedc0,original,&run);
    if (logFile) fprintf(logFile,"%s\n",ok?"ready":"unsupported render slot");
}
} // namespace lu::face
