#pragma once
#include "../shared/mod_paths.h"
#include <cstdio>
#include <atomic>
#include "environment.h"
#include "probe_cube.h"

// Temporary Wonderland environment trace. Only observe objects during native callbacks.
namespace lu::environment {
using Dispatch=bool (__fastcall*)(BYTE*,void*,const BYTE*);
using Tick=void (__fastcall*)(BYTE*,void*,float,float);
static Dispatch dispatch;
static Tick tick;
static HANDLE file=INVALID_HANDLE_VALUE;
static SRWLOCK lock=SRWLOCK_INIT;
static probe::Scene current;
probe::Scene snapshot() {
    AcquireSRWLockShared(&lock);
    auto scene=current;
    ReleaseSRWLockShared(&lock);
    return scene;
}
static unsigned rows;
static bool diagnostics;
static std::atomic<bool> observing{false};
static bool logging;
// The scene event is not repeated on resume. Defer the INI lookup to the next active sample.
static int pendingWorld=-1,pendingScene=-1;
static void configure(bool probes,bool vanilla) {
    observing.store(!vanilla && (probes || logging),std::memory_order_relaxed);
}
// Called only on the level thread. Mirror the layer-zero terrain lookup and
// read the count tested by LevelIsSceneLoaded without walking every object.
static void queryStream(BYTE* owner,BYTE* zone,float x,float z,probe::Streaming& s) {
    __try {
        BYTE* base=clientBase();
        if (!base || !zone) return;
        s.active=owner[0xc4]!=0;
        if (!s.active) return;
        using Terrain=BYTE (__thiscall*)(BYTE*,float,float);
        using Find=BYTE* (__thiscall*)(BYTE*,int,int);
        int id=reinterpret_cast<Terrain>(base+0xc69010)(owner+0x24,x,z);
        if (id==255) return;
        s.terrain=id;
        auto scene=reinterpret_cast<Find>(base+0x86290)(zone,id,0);
        if (scene) s.pending=*reinterpret_cast<const int*>(scene+0x4c);
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        s.fault=true;
    }
}
static void streamTick(BYTE* owner,BYTE* zone,ULONGLONG now) {
    static std::wstring key;
    static std::optional<probe::Position> origin;
    static ULONGLONG refresh;
    auto& s=current.stream;
    if (s.fault) return;
    auto section=current.section();
    if (section!=key || now>=refresh) {
        key=section;
        origin=probe::position(key.c_str());
        refresh=now+500;
    }
    s.sampled=now;
    s.terrain=s.pending=s.active=-1;
    if (origin) queryStream(owner,zone,(*origin)[0],(*origin)[2],s);
}
static thread_local float focusX,focusZ,zoom;
static thread_local ULONGLONG focusTime;
void cameraFocus(float x,float z,float distance) {
    if (file==INVALID_HANDLE_VALUE || !observing.load(std::memory_order_relaxed)) return;
    focusX=x;
    focusZ=z;
    zoom=distance;
    focusTime=GetTickCount64();
}
static void write(const char* s) {
    DWORD written;
    WriteFile(file,s,static_cast<DWORD>(strlen(s)),&written,nullptr);
}

static void sample(BYTE* owner,const char* event,int scene,int bound,bool periodic) {
    static ULONGLONG last;
    static unsigned previous=~0u;
    const auto now=GetTickCount64();
    BYTE* env=owner+0xe0;
    unsigned mask=0;
    float clocks[8]{};
    for(unsigned i=0;i<8;++i) {
        BYTE* channel=env+0x244+i*12;
        if(channel[1]==1) {
            mask|=1u<<i;
            memcpy(&clocks[i],channel+4,4);
        }
    }
    int world=-1;
    BYTE* zone=*reinterpret_cast<BYTE**>(owner+0xc8);
    if(zone) world=*reinterpret_cast<const WORD*>(zone+0x30);
    if (scene<0 && pendingWorld==world) scene=pendingScene;
    pendingScene=pendingWorld=-1;
    const auto name=*reinterpret_cast<const char**>(env+0x318);
    char label[64]{};
    for(unsigned i=0;name && i<sizeof label-1 && name[i];++i) {
        char c=name[i];
        label[i]=(c>=' ' && c<='~' && c!=',' && c!='"')?c:'_';
    }
    if (current.world!=world) {
        current.overrideScene=-1;
        current.stream={};
    }
    auto& s=current.stream;
    s.mask=mask;
    if (scene>=0) {
        s.eventScene=scene;
        s.bound=bound;
    }
    if (scene>=0 && world>=0) {
        wchar_t key[64];
        swprintf_s(key,L"%d.Scene%d",world,scene);
        current.overrideScene=probe::position(key) ? scene : -1;
    }
    current.world=world;
    memcpy(current.group,label,sizeof label);
    current.blend=1;
    for (unsigned i=0;i<8;++i)
        if ((mask&(1u<<i)) && std::isfinite(clocks[i])) {
            current.blend=std::clamp(clocks[i],0.f,1.f);
            break;
        }
    static int lastPending=-1,lastTerrain=-1,lastActive=-1;
    if (diagnostics) {
        if (!periodic) {
            s.sampled=0;
            s.terrain=s.pending=s.active=-1;
        } else if (world>=0) {
            streamTick(owner,zone,now);
            if (s.pending!=lastPending || s.terrain!=lastTerrain || s.active!=lastActive) periodic=false;
            lastPending=s.pending;
            lastTerrain=s.terrain;
            lastActive=s.active;
        }
    }
    if (file==INVALID_HANDLE_VALUE || rows>=30000) return;
    if(periodic && previous==mask && now-last<(mask?100:500)) return;
    previous=mask;
    last=now;
    const bool fresh=focusTime && now-focusTime<500;
    char line[512];
    int n=_snprintf_s(line,sizeof line,_TRUNCATE,
        "%llu,%s,%d,%d,%d,%s,%.5g,%u,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%.5g,%d,%.3f,%.3f,%.3f,%d,%d,%d,%d,%d,%d\n",
        now,event?event:"tick",world,scene,bound,label,*reinterpret_cast<float*>(env+0x300),mask,
        clocks[0],clocks[1],clocks[2],clocks[3],clocks[4],clocks[5],clocks[6],clocks[7],
        int(fresh),fresh?focusX:0,fresh?focusZ:0,fresh?zoom:0,s.eventScene,s.active,s.terrain,s.pending,s.loaded(),int(s.fault));
    if(n>0) write(line);
    ++rows;
}

static void record(BYTE* owner,const char* event,const BYTE* msg=nullptr) {
    AcquireSRWLockExclusive(&lock);
    __try {
        const int scene=msg ? *reinterpret_cast<const int*>(msg+8) : -1;
        if (observing.load(std::memory_order_relaxed)) {
            sample(owner,event,scene,msg?int(msg[12]):-1,event==nullptr);
        } else if (scene>=0) {
            auto zone=*reinterpret_cast<BYTE**>(owner+0xc8);
            pendingWorld=zone ? *reinterpret_cast<const WORD*>(zone+0x30) : -1;
            pendingScene=scene;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        current={};
        if (file!=INVALID_HANDLE_VALUE && rows<30000) write("# invalid environment layout, trace stopped\n");
        rows=30000;
    }
    ReleaseSRWLockExclusive(&lock);
}
static void __fastcall observeTick(BYTE* owner,void*,float time,float dt) {
    tick(owner,nullptr,time,dt);
    if (observing.load(std::memory_order_relaxed)) record(owner,nullptr);
}
static bool __fastcall observeEvent(BYTE* owner,void*,const BYTE* msg) {
    unsigned id=*reinterpret_cast<const unsigned*>(msg+4);
    bool result=dispatch(owner,nullptr,msg);
    if(id==0x1c72) record(owner,"scene",msg);
    if (observing.load(std::memory_order_relaxed)) {
        if(id==0x1bf0) record(owner,"settings");
        if(id==0x1c78) record(owner,"bindings");
    }
    return result;
}
static void install(bool automatic) {
    wchar_t path[MAX_PATH];
    auto base=clientBase();
    bool trace=debugPath(path) && GetPrivateProfileIntW(L"Logging",L"LogEnvironment",0,path)==1;
    diagnostics=automatic && debugPath(path) && GetPrivateProfileIntW(L"Logging",L"CaptureFace",0,path)==1;
    logging=trace;
    trace|=diagnostics;
    if (!base || (!trace && !automatic)) return;
    if (trace) {
        auto name=logsPath(path,wcsrchr(path,L'\\')+1);
        if (name) {
            swprintf_s(name,MAX_PATH-(name-path),L"LU-env-%lu-%llu.csv",GetCurrentProcessId(),GetTickCount64());
            file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if (file!=INVALID_HANDLE_VALUE)
                write("ms,event,world,scene,bound,configuration,duration,mask,t0,t1,t2,t3,t4,t5,t6,t7,hasFocus,focusX,focusZ,zoom,lastScene,active,terrainScene,pending,loaded,fault\n");
        }
    }
    bool ok=replaceSlot(base,0x116e5f8,0xc8c490,tick,&observeTick) &&
            replaceSlot(base,0x116e600,0xc8d500,dispatch,&observeEvent);
    if (file!=INVALID_HANDLE_VALUE) write(ok ? "# ready\n" : "# unsupported dispatch table\n");
}
} // namespace lu::environment
