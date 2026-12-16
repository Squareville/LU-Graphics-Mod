#pragma once
#include "msaa.h"
#include "casters.h"
#include "lights.h"

namespace lu {
// Optional, device-local state. All entry points run on the client render thread.
enum class AoView { normal, isolated, bypass, applied, coverage, fresnel, shadow, normals, casters, bounce, specular, reflection, lights };
inline bool diagnostic(AoView mode) {
    return mode == AoView::lights || mode == AoView::reflection || mode == AoView::specular || mode == AoView::bounce || mode == AoView::isolated || mode == AoView::applied || mode == AoView::coverage || mode == AoView::fresnel || mode == AoView::shadow || mode == AoView::normals || mode == AoView::casters;
}
struct Catalog;
struct SpecularSettings {
    bool enabled=false, debug=false;
    float strength=.25f, exponent=96;
};
struct ReflectionSettings {
    bool enabled=false, fullResolution=false;
    int debug=0, quality=2;
    float strength=.50f, grazing=.50f, plastic=.40f, polished=.10f, brushed=.55f, distance=40;
};
struct ShadowSettings {
    LightSettings lights;
    ReflectionSettings ssr;
    SpecularSettings specular;
    Categories groups;
    const Catalog* catalog=nullptr;
    bool enabled = false;
    bool pcss = false;
    bool receiverPlane = true;
    bool inspectorHotkey = true;
    float distance=160.f, frontendDistance=40.f;
    float coverage(int frontend) const { return frontend==1 ? frontendDistance : distance; }
};
struct Bloom;
Bloom* create_bloom(bool bloom, bool gtao) noexcept;
void destroy_bloom(Bloom*);
void begin_bloom(Bloom*, IDirect3DDevice9*, const Msaa&, bool, AoView, ShadowSettings, float bleed, float aoStrength);
void before_clear(Bloom*, IDirect3DDevice9*, DWORD);
void change_target(Bloom*, IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
void change_depth(Bloom*, IDirect3DDevice9*, IDirect3DSurface9*);
void touch_surface(Bloom*, IDirect3DDevice9*, const Msaa&, IDirect3DSurface9*);
bool circle_shadow(Bloom*, IDirect3DDevice9*);
void before_draw(Bloom*, IDirect3DDevice9*);
void record_emitter(Bloom*, IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
void finish_bloom(Bloom*, IDirect3DDevice9*);
void cancel_bloom(Bloom*);
void start_trace(Bloom*,const wchar_t*);
void stop_trace(Bloom*);
void trace_target(Bloom*,IDirect3DDevice9*,const char*,DWORD slot=0,IDirect3DSurface9* surface=nullptr,
                  DWORD flags=0,DWORD rects=0,float z=0,DWORD stencil=0);
void trace_draw(Bloom*,IDirect3DDevice9*,const char*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT,UINT);
void present_bloom(Bloom*,IDirect3DDevice9*);
} // namespace lu
