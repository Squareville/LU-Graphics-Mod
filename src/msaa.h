#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define CINTERFACE
#include <windows.h>
#include <d3d9.h>
#include <memory>

namespace lu {
template<class Interface>
struct Release {
    void operator()(Interface* object) const { object->lpVtbl->Release(object); }
};

template<class Interface>
using Com = std::unique_ptr<Interface, Release<Interface>>;

struct Msaa {
    Com<IDirect3DSurface9> stock_color, stock_depth;
    Com<IDirect3DSurface9> color, depth, cached_color, cached_depth;
    D3DVIEWPORT9 stock_viewport{};
    bool unavailable = false;

    // The next backbuffer clear sharing this depth is the native composite.
    Com<IDirect3DSurface9> intermediateDepth;
    bool clear(IDirect3DDevice9*, D3DMULTISAMPLE_TYPE, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
    HRESULT install(IDirect3DDevice9*, IDirect3DSurface9*, D3DMULTISAMPLE_TYPE, D3DCOLOR);
    void before_clear(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, float);
    HRESULT finish(IDirect3DDevice9*, bool resolve = true);
    void surface_access(IDirect3DDevice9* device, IDirect3DSurface9* surface) {
        if (surface && surface == stock_color.get()) finish(device);
    }

    struct DrawGuard {
        IDirect3DDevice9* device;
        bool restore = false;
        DrawGuard(const Msaa&, IDirect3DDevice9*);
        ~DrawGuard();
    };
};
} // namespace lu
