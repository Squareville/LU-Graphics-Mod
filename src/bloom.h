#pragma once
#include "passes.h"
#include "settings.h"
#include <string_view>
#include <vector>

namespace lu {
template<class T> struct ShaderCache;

enum class EmissivePigment { brick, vertex, texture, vertex_texture, unlit };
struct EmissiveMaterial {
    EmissivePigment pigment;
    bool super;
};

struct BloomWorkspace {
    struct Targets {
        TextureTarget scene, output, sampled_extract;
        std::array<TextureTarget, 4> levels, horizontal;
        D3DMULTISAMPLE_TYPE samples = D3DMULTISAMPLE_NONE;
        DWORD quality = 0;
    } targets;
    std::array<Com<IDirect3DPixelShader9>, 4> extract;
    Com<IDirect3DPixelShader9> decimate, blur, compose, publish, debug, unlit, combine;
    unsigned idle_frames = 0;
};

class Bloom {
    BloomWorkspace work;
    std::vector<IndexedReplay> draws;
    std::vector<EmissiveMaterial> materials;
    bool used=false;

public:
    BloomSettings settings;
    bool pending() const { return !draws.empty(); }
    void clear() { draws.clear(); materials.clear(); }
    // False means the replay is incomplete and the scene must be discarded.
    bool record(IDirect3DDevice9*, std::string_view pixel, std::string_view vertex,
                ShaderCache<IDirect3DVertexShader9>&, IndexedReplay);
    void finish(IDirect3DDevice9*, IDirect3DSurface9*, bool debug);
    void present();
};
} // namespace lu
