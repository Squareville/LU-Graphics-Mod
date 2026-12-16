#pragma once
#include "msaa.h"
#include <array>
#include <functional>
#include <span>

namespace lu {
struct TextureTarget {
    Com<IDirect3DTexture9> texture;
    Com<IDirect3DSurface9> surface;
    UINT width = 0, height = 0;
};

struct IndexedReplay {
    Com<IDirect3DStateBlock9> state;
    D3DPRIMITIVETYPE type;
    INT base;
    UINT min_vertex, vertex_count, start_index, primitives;
};

HRESULT qualify_stable_indexed_geometry(IDirect3DDevice9* device);
HRESULT create_texture_target(IDirect3DDevice9* device, UINT width, UINT height, TextureTarget& target,
                              D3DFORMAT format = D3DFMT_X8R8G8B8);
HRESULT create_pixel_shader(IDirect3DDevice9* device, const DWORD* bytecode, Com<IDirect3DPixelShader9>& output);
HRESULT draw_depth_equal_replay(IDirect3DDevice9* device, const TextureTarget& target,
                                std::span<const IndexedReplay> draws, const std::function<HRESULT(size_t)>& bind, bool rebuild_depth = false);
HRESULT isolate_linear_table_fog(IDirect3DDevice9* device);
HRESULT draw_pixel_pass(IDirect3DDevice9* device, IDirect3DSurface9* destination, UINT width, UINT height,
                        IDirect3DPixelShader9* pixel, IDirect3DTexture9* input,
                        D3DTEXTUREFILTERTYPE filter, std::span<const float> constants = {},
                        IDirect3DTexture9* second = nullptr, bool additive = false,
                        std::span<IDirect3DTexture9* const> extra_inputs = {}, bool write_alpha = false,
                        const RECT* destination_rect = nullptr,
                        IDirect3DSurface9* multiply_depth = nullptr, bool isolate = false,
                        bool premultiplied = false, DWORD linearFrom = 16,
                        IDirect3DSurface9* auxiliary = nullptr);


} // namespace lu
