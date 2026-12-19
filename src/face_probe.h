#pragma once
#include "client_hook.h"
#include "probe_cube.h"
#include "../shared/mod_paths.h"
#include <cstdio>
#include <share.h>
#include <algorithm>
#include "shader_cache.h"
#include "geometry.h"
#include <cstring>

#include "environment_probe.h"

// LU 1.10.64 environment capture. Only enter Gamebryo at the start of an idle render update.
namespace lu::face {
using Run=unsigned (__fastcall*)(BYTE*,void*,float,float);
static Run original;
static thread_local IDirect3DDevice9* device;
static thread_local bool active,enabled;
static thread_local unsigned draws;
static FILE* logFile;


// Gamebryo camera columns are forward, up and right. Use D3D cube face
// order and up vectors, then reverse each scanline for D3D handedness.
struct View { const wchar_t* name; float rotation[9]; };
static constexpr View views[]={
    {L"px",{ 1,0, 0,  0,1,0,  0, 0, 1}},
    {L"nx",{-1,0, 0,  0,1,0,  0, 0,-1}},
    {L"py",{ 0,0,-1,  1,0,0,  0,-1, 0}},
    {L"ny",{ 0,0,-1, -1,0,0,  0, 1, 0}},
    {L"pz",{ 0,0,-1,  0,1,0,  1, 0, 0}},
    {L"nz",{ 0,0, 1,  0,1,0, -1, 0, 0}},
};
static bool readFace(IDirect3DDevice9* d,IDirect3DSurface9* rt,probe::Face& pixels) {
    D3DSURFACE_DESC desc{};
    if (FAILED(rt->lpVtbl->GetDesc(rt,&desc))) return false;
    if (logFile) fprintf(logFile,"format=%u samples=%u\n",desc.Format,desc.MultiSampleType);
    if (desc.Width!=128 || desc.Height!=128 || (desc.Format!=D3DFMT_A8R8G8B8 && desc.Format!=D3DFMT_X8R8G8B8)) return false;
    IDirect3DSurface9* raw=nullptr;
    auto api=d->lpVtbl;
    if (FAILED(api->CreateOffscreenPlainSurface(d,128,128,desc.Format,D3DPOOL_SYSTEMMEM,&raw,nullptr))) return false;
    Com<IDirect3DSurface9> cpu(raw);
    if (FAILED(api->GetRenderTargetData(d,rt,raw))) return false;
    D3DLOCKED_RECT bits{};
    if (FAILED(raw->lpVtbl->LockRect(raw,&bits,nullptr,D3DLOCK_READONLY))) return false;
    for (int y=0;y<128;++y) {
        auto row=reinterpret_cast<const DWORD*>(static_cast<BYTE*>(bits.pBits)+y*bits.Pitch);
        std::reverse_copy(row,row+128,pixels.data()+y*128);
    }
    raw->lpVtbl->UnlockRect(raw);
    unsigned changed=0;
    for (auto& pixel:pixels) {
        pixel|=0xff000000;
        if (pixel!=pixels[0]) ++changed;
    }
    if (logFile) fprintf(logFile,"pixels unlike top left=%u\n",changed);
    return true;
}

static void saveFaces(const probe::Cube& cube,ULONGLONG batch) {
    static unsigned sequence=0;
    wchar_t path[MAX_PATH];
    auto name=logsPath(path,settingsPath(path));
    if (!name) return;
    *name=0;
    const auto slot=probe::historyName(sequence++);
    fprintf(logFile,"cube=%llu history=%ls\n",batch,slot.c_str());
    for (size_t i=0;i<cube.size();++i) {
        const auto face=views[i].name;
        probe::FaceStats stats(cube[i]);
        fprintf(logFile,"cube=%llu image=%ls hash=%016llx mean=%.3f black=%u\n",
                batch,face,stats.hash,stats.mean,stats.black);
        if (!probe::writeFace(path,probe::cache.selected,face,cube[i]))
            fprintf(logFile,"debug image failed: %ls\n",face);
        if (!probe::writeFace(path,slot,face,cube[i]))
            fprintf(logFile,"history image failed: %ls\n",face);
    }
}

struct Counts {
    ShaderCache<IDirect3DPixelShader9> pixels;
    ShaderCache<IDirect3DVertexShader9> vertices;
    unsigned terrain{},sky{},presents{};
};
static thread_local Counts* counts;
static thread_local unsigned followFrames;
static thread_local Counts gameplay;

static void suspend() {
    if (counts==&gameplay) {
        counts=nullptr;
        followFrames=0;
        gameplay={};
    }
    probe::visible=false;
}

static void presented() {
    if (!followFrames || counts!=&gameplay) return;
    if (logFile) fprintf(logFile,"gameplay draws=%u terrain=%u sky=%u\n",draws,gameplay.terrain,gameplay.sky);
    draws=gameplay.terrain=gameplay.sky=0;
    if (!--followFrames) {
        counts=nullptr;
        gameplay={};
    }
}

static bool skipDraw() noexcept {
    ++draws;
    try {
        IDirect3DPixelShader9* ps=nullptr;
        IDirect3DVertexShader9* vs=nullptr;
        device->lpVtbl->GetPixelShader(device,&ps);
        auto pixel=counts->pixels.identify(ps);
        device->lpVtbl->GetVertexShader(device,&vs);
        ReplayMaterial material{pixel,counts->vertices.identify(vs),-1,-1,Caster::other,false};
        // The login animation and equipped characters must not bake themselves
        // into the lighting. Leave unknown environment programs untouched.
        if (active) {
            auto m=lookupMaterial(pixel,material.vs);
            if (m && m->caster!=Caster::other) return true;
        }
        if (material.terrainSurface) ++counts->terrain;
        if (pixel=="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777") ++counts->sky;
    } catch (const std::bad_alloc&) {}
    return false;
}

// Internal 1.10.64 Gamebryo register conventions, isolated from the frame code.
static BYTE* groupFor(BYTE* renderer,BYTE* buffer,BYTE* makeGroup) {
    BYTE* result;
    __asm {
        mov esi,renderer
        push 1
        push 0
        push buffer
        call makeGroup
        add esp,12
        mov result,eax
    }
    return result;
}
static bool beginGroup(BYTE* renderer,BYTE* targetGroup,BYTE* beginFn) {
    bool ok;
    __asm {
        push 7
        push targetGroup
        mov eax,renderer
        call beginFn
        mov ok,al
    }
    return ok;
}
static bool endGroup(BYTE* renderer,BYTE* endFn) {
    bool ok;
    __asm {
        mov esi,renderer
        call endFn
        mov ok,al
    }
    return ok;
}
struct Ref {
    BYTE* ptr;
    explicit Ref(BYTE* p):ptr(p) {
        if (ptr) InterlockedIncrement(reinterpret_cast<LONG*>(ptr+4));
    }
    ~Ref() {
        if (ptr && !InterlockedDecrement(reinterpret_cast<LONG*>(ptr+4)))
            reinterpret_cast<void (__thiscall*)(BYTE*)>((*reinterpret_cast<void***>(ptr))[1])(ptr);
    }
};

static bool render(BYTE* base,BYTE* renderer,BYTE* manager,BYTE* game,const View& view,const probe::Position& pos,BYTE* group,Com<IDirect3DSurface9>& result) {
    bool rendered=false;
    using Frame=bool (__thiscall*)(BYTE*);
    if (!reinterpret_cast<Frame>(base+0x59cf0)(renderer)) return false;
    if (beginGroup(renderer,group,base+0x21b90)) {
        IDirect3DSurface9* current=nullptr;
        device->lpVtbl->GetRenderTarget(device,0,&current);
        result.reset(current);
        D3DSURFACE_DESC desc{};
        alignas(16) BYTE camera[0x130]{};
        auto init=base+0xd39e30;
        __asm {
            lea eax,camera
            call init
        }
        float transform[]={0,0,0, 0,0,0, 0,0,0, pos[0],pos[1],pos[2],1};
        memcpy(transform,view.rotation,sizeof view.rotation);
        memcpy(camera+0x2c,transform,sizeof transform);
        float frustum[]={-1,1,1,-1,0.5f,2000,0};
        reinterpret_cast<void (__fastcall*)(void*,float*)>(base+0xd39370)(camera,frustum);
        reinterpret_cast<void (__thiscall*)(void*,float,int)>(base+0xd66ca0)(camera,0,1);
        auto bind=reinterpret_cast<int (__cdecl*)(BYTE*)>(base+0xca4500);
        auto cull=reinterpret_cast<void (__thiscall*)(BYTE*,BYTE*,BYTE*)>(base+0xca9540);
        auto phase=reinterpret_cast<void (__thiscall*)(BYTE*,unsigned,BYTE*)>(base+0xc95260);
        if (current && SUCCEEDED(current->lpVtbl->GetDesc(current,&desc)) &&
            desc.Width==128 && desc.Height==128 && !memcmp(camera+0x60,transform,sizeof transform) && bind(camera)) {
            // Same active environment list as RenderManager::Run. Include the
            // separate shader-zero pass between phases 2 and 4 like the main view.
            cull(manager,manager+0x64,camera);
            for (unsigned pass:{1u,2u,4u,8u,16u,32u,128u}) {
                unsigned before=draws;
                phase(manager,pass,camera);
                if (logFile) fprintf(logFile,"phase=%u draws=%u\n",pass,draws-before);
                if (pass==2) {
                    before=draws;
                    reinterpret_cast<void (__thiscall*)(BYTE*,BYTE*)>(base+0xc95380)(manager,camera);
                    if (logFile) fprintf(logFile,"special draws=%u\n",draws-before);
                }
            }
            rendered=bind(game)!=0;
            // Run will rebuild visibility once for the main view.
        }
        reinterpret_cast<void (__thiscall*)(void*)>(base+0xd39e20)(camera);
        if (!endGroup(renderer,base+0x21c30)) rendered=false;
    }
    if (!reinterpret_cast<Frame>(base+0x59d40)(renderer)) rendered=false;
    return rendered;
}

struct State {
    IDirect3DDevice9* d;
    Com<IDirect3DSurface9> color[4],depth;
    D3DVIEWPORT9 vp{};
    RECT scissor{};
    DWORD slots{};
    bool take() {
        auto a=d->lpVtbl;
        D3DCAPS9 caps{};
        if (FAILED(a->GetDeviceCaps(d,&caps)) || FAILED(a->GetViewport(d,&vp)) ||
            FAILED(a->GetScissorRect(d,&scissor))) return false;
        slots=(std::min)(4ul,caps.NumSimultaneousRTs);
        for (DWORD i=0;i<slots;++i) {
            IDirect3DSurface9* s=nullptr;
            auto hr=a->GetRenderTarget(d,i,&s);
            if (FAILED(hr) && (!i || hr!=D3DERR_NOTFOUND)) return false;
            color[i].reset(s);
        }
        IDirect3DSurface9* z=nullptr;
        auto hr=a->GetDepthStencilSurface(d,&z);
        if (FAILED(hr) && hr!=D3DERR_NOTFOUND) return false;
        depth.reset(z);
        return true;
    }
    bool restore() {
        auto a=d->lpVtbl;
        bool ok=SUCCEEDED(a->SetDepthStencilSurface(d,nullptr));
        for (DWORD i=1;i<slots;++i) ok&=SUCCEEDED(a->SetRenderTarget(d,i,nullptr));
        for (DWORD i=0;i<slots;++i) ok&=SUCCEEDED(a->SetRenderTarget(d,i,color[i].get()));
        ok&=SUCCEEDED(a->SetDepthStencilSurface(d,depth.get()));
        // Gamebryo owns the shader and render-state caches. Applying a raw
        // state block here would change the device without updating them.
        ok&=SUCCEEDED(a->SetViewport(d,&vp));
        ok&=SUCCEEDED(a->SetScissorRect(d,&scissor));
        return ok;
    }
    bool verify() {
        auto a=d->lpVtbl;
        D3DVIEWPORT9 current{};
        RECT clip{};
        bool ok=SUCCEEDED(a->GetViewport(d,&current)) && !memcmp(&current,&vp,sizeof vp)
            && SUCCEEDED(a->GetScissorRect(d,&clip)) && EqualRect(&clip,&scissor);
        for (DWORD i=0;i<=slots;++i) {
            IDirect3DSurface9* s=nullptr;
            auto hr=i==slots?a->GetDepthStencilSurface(d,&s):a->GetRenderTarget(d,i,&s);
            Com<IDirect3DSurface9> held(s);
            ok&=(SUCCEEDED(hr)||hr==D3DERR_NOTFOUND) && s==(i==slots?depth.get():color[i].get());
        }
        return ok;
    }
};
static void capture(BYTE* owner,const probe::Position& pos) {
    auto base=clientBase();
    if (!base || !device) return;
    auto renderer=*reinterpret_cast<BYTE**>(owner+0x60);
    auto manager=*reinterpret_cast<BYTE**>(owner+0x64);
    if (!renderer || !manager || renderer!=*reinterpret_cast<BYTE**>(base+0x1489414) ||
        *reinterpret_cast<DWORD*>(renderer+0x94)!=0) { if (logFile) fprintf(logFile,"renderer not idle\n"); return; }
    auto d=device;
    auto api=d->lpVtbl;
    auto game=*reinterpret_cast<BYTE**>(manager+0x74);
    if (!game || !*reinterpret_cast<void**>(manager+0x6c) || renderer[0x90] ||
        api->TestCooperativeLevel(d)!=D3D_OK) return;
    State state{d};
    if (!state.take()) { if (logFile) fprintf(logFile,"snapshot failed\n"); return; }
    BYTE before[0x124]{};
    memcpy(before,game,sizeof before);
    if (logFile) {
        float rotation[9];
        memcpy(rotation,before+0x60,sizeof rotation);
        fprintf(logFile,"forward=%.5f,%.5f,%.5f up=%.5f,%.5f,%.5f\n",
                rotation[0],rotation[3],rotation[6],rotation[1],rotation[4],rotation[7]);
        float eye[3];
        memcpy(eye,before+0x84,sizeof eye);
        fprintf(logFile,"camera position=%.3f,%.3f,%.3f\n",eye[0],eye[1],eye[2]);
    }
    const DWORD prefs[]={6,2,0};
    using Create=BYTE* (__cdecl*)(unsigned,unsigned,BYTE*,const DWORD*,unsigned);
    Ref texture(reinterpret_cast<Create>(base+0xe39980)(128,128,renderer,prefs,0x100));
    if (!texture.ptr) return;
    auto buffer=reinterpret_cast<BYTE* (__thiscall*)(BYTE*)>((*reinterpret_cast<void***>(texture.ptr))[0x50/4])(texture.ptr);
    if (!buffer) return;
    // Require a private depth surface. Never clear the gameplay depth buffer.
    Ref group(groupFor(renderer,buffer,base+0xd5f950));
    if (!group.ptr) return;
    // Idle/ready checks can be transient. Only mark an attempt once the
    // private render target exists, so an unavailable device can retry.
    probe::cache.cubes.try_emplace(probe::cache.selected);
    if (logFile) fprintf(logFile,"capture=%ls position=%.3f,%.3f,%.3f\n",probe::cache.selected.c_str(),pos[0],pos[1],pos[2]);
    auto pending=std::unique_ptr<probe::Cube>(new(std::nothrow) probe::Cube);
    if (!pending) return;
    const auto batch=GetTickCount64();
    unsigned saved=0,totalDraws=0;
    Counts stats{};
    counts=&stats;
    active=true;
    for (const auto& view:views) {
        draws=stats.terrain=stats.sky=stats.presents=0;
        if (logFile) fprintf(logFile,"cube=%llu face=%ls\n",batch,view.name);
        Com<IDirect3DSurface9> result;
        bool rendered=render(base,renderer,manager,game,view,pos,group.ptr,result);
        bool same=*reinterpret_cast<BYTE**>(manager+0x74)==game && !memcmp(before+0x2c,game+0x2c,sizeof before-0x2c);
        auto status=*reinterpret_cast<DWORD*>(renderer+0x94);
        if (logFile) fprintf(logFile,"draws=%u terrain=%u sky=%u blockedPresents=%u camera=%d state=%lu rendered=%d\n",
            draws,stats.terrain,stats.sky,stats.presents,same,status,rendered);
        if (!same || !rendered || status || !result || !readFace(d,result.get(),(*pending)[saved])) break;
        totalDraws+=draws;
        ++saved;
    }
    bool restored=state.restore();
    bool verified=state.verify();
    active=false;
    counts=nullptr;
    if (saved==std::size(views) && totalDraws && restored && verified) {
        Com<IDirect3DCubeTexture9> cube;
        if (probe::upload(d,*pending,cube)) {
            probe::cache.publish(std::move(cube));
            if (logFile) {
                fprintf(logFile,"published=%ls\n",probe::cache.selected.c_str());
                saveFaces(*pending,batch);
            }
        }
    }
    if (logFile) fprintf(logFile,"restored=%d verified=%d\n",restored,verified);
    if (logFile) fprintf(logFile,"cube=%llu saved=%u elapsed=%llu ms\n",batch,saved,GetTickCount64()-batch);
    draws=gameplay.terrain=gameplay.sky=0;
    if (logFile) { counts=&gameplay; followFrames=3; }
}

static bool hotkeys;
static void update(BYTE* owner) {
    static bool held=false;
    bool key=hotkeys && GetAsyncKeyState(VK_CONTROL)<0 && GetAsyncKeyState('9')<0;
    DWORD pid=0;
    bool force=key && !held && GetWindowThreadProcessId(GetForegroundWindow(),&pid) && pid==GetCurrentProcessId();
    held=key;
    auto visible=probe::visible;
    probe::visible=false;
    auto scene=environment::snapshot();
    int front=frontendActive();
    if (front==1) scene={};
    auto& cache=probe::cache;
    bool changed=cache.selected!=scene.section();
    cache.select(scene);
    if (logFile && (changed || force)) {
        fprintf(logFile,"selection=%llu previous=%d cacheBlend=%.5f group=%s override=%d\n",
                GetTickCount64(),int(cache.previous!=nullptr),cache.blend,scene.group,scene.overrideScene);
    }
    if (changed || force) {
        cache.setOrigin(probe::position(cache.selected.c_str()));
        if (logFile) fprintf(logFile,"scene=%ls frontend=%d cached=%d authored=%d\n",
            cache.selected.c_str(),front,!!cache.current,int(cache.origin.has_value()));
    }
    // Login starts rendering the loading minifig before the backdrop.
    static ULONGLONG stageReady=0;
    if (changed) stageReady=0;
    if (!cache.origin) return;
    if (scene.world<0 && visible && !stageReady) stageReady=GetTickCount64()+1000;
    bool ready=!changed && visible && (!stageReady || GetTickCount64()>=stageReady);
    if ((!ready && !force) || (scene.world<0 && front==0)) return;
    if (force || (!cache.current && !cache.cubes.contains(cache.selected))) {
        if (logFile) {
            const auto& s=scene.stream;
            fprintf(logFile,"attempt=%llu trigger=%s key=%ls ready=%d scene=%d bound=%d mask=%u blend=%.5f "
                    "sample=%llu active=%d terrainScene=%d pending=%d loaded=%d fault=%d\n",
                    GetTickCount64(),force?"manual":"auto",cache.selected.c_str(),int(ready),s.eventScene,
                    s.bound,s.mask,scene.blend,s.sampled,s.active,s.terrain,s.pending,s.loaded(),int(s.fault));
        }
        capture(owner,*cache.origin);
    }
}
static unsigned __fastcall run(BYTE* owner,void*,float time,float dt) {
    if (enabled && device && !active) {
        try { update(owner); } catch (const std::bad_alloc&) {}
    }
    return original(owner,nullptr,time,dt);
}
static void install(bool requested,bool shortcuts) {
    if (!requested) return;
    auto base=clientBase();
    if (!base) return;
    hotkeys=shortcuts;
    wchar_t path[MAX_PATH];
    if (debugPath(path) && GetPrivateProfileIntW(L"Logging",L"CaptureFace",0,path)==1) {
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
