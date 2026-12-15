#pragma once
#include "msaa.h"

namespace lu {
// Optional, device-local state. All entry points run on the client render thread.
enum class AoView { normal, isolated, bypass, applied, coverage, fresnel };
inline bool diagnostic(AoView mode) {
    return mode == AoView::isolated || mode == AoView::applied || mode == AoView::coverage || mode == AoView::fresnel;
}
struct Bloom;
Bloom* create_bloom(bool bloom, bool gtao) noexcept;
void destroy_bloom(Bloom*);
void begin_bloom(Bloom*, IDirect3DDevice9*, const Msaa&, DWORD, const D3DRECT*, DWORD, float, DWORD, bool, AoView);
void before_clear(Bloom*, IDirect3DDevice9*, DWORD);
void change_target(Bloom*, IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
void change_depth(Bloom*, IDirect3DDevice9*, IDirect3DSurface9*);
void touch_surface(Bloom*, IDirect3DDevice9*, const Msaa&, IDirect3DSurface9*);
void before_draw(Bloom*, IDirect3DDevice9*);
void record_emitter(Bloom*, IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
void finish_bloom(Bloom*, IDirect3DDevice9*);
void cancel_bloom(Bloom*);
void present_bloom(Bloom*);
} // namespace lu
