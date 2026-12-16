#pragma once
#include "settings.h"

namespace lu {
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
