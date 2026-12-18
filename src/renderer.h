#pragma once
#include "settings.h"

namespace lu {
struct Renderer;
struct Controls;
Renderer* create_renderer(const Settings&) noexcept;
void destroy_renderer(Renderer*);
void begin_scene(Renderer*, IDirect3DDevice9*, const Msaa&, const Controls&);
void before_clear(Renderer*, IDirect3DDevice9*, DWORD);
void change_target(Renderer*, IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
void change_depth(Renderer*, IDirect3DDevice9*, IDirect3DSurface9*);
void touch_surface(Renderer*, IDirect3DDevice9*, const Msaa&, IDirect3DSurface9*);
bool circle_shadow(Renderer*, IDirect3DDevice9*);
void before_draw(Renderer*, IDirect3DDevice9*);
bool replace_blur(Renderer*, IDirect3DDevice9*, float scale);
void record_indexed(Renderer*, IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
void finish_scene(Renderer*, IDirect3DDevice9*);
void cancel_scene(Renderer*);
void start_trace(Renderer*,const wchar_t*);
void stop_trace(Renderer*);
void trace_target(Renderer*,IDirect3DDevice9*,const char*,DWORD slot=0,IDirect3DSurface9* surface=nullptr,
                  DWORD flags=0,DWORD rects=0,float z=0,DWORD stencil=0);
void trace_draw(Renderer*,IDirect3DDevice9*,const char*,D3DPRIMITIVETYPE,INT,UINT,UINT,UINT,UINT,UINT);
void present_frame(Renderer*,IDirect3DDevice9*);
} // namespace lu
