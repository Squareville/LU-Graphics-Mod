#pragma once
#include "passes.h"
#include "bloom.h"
#include <vector>
#include <string_view>

namespace lu {
enum class Emission { none, uniform, vertex };
struct AoMaterial {
    std::string_view ps, vs;
    int clip;
    bool receiver, world_normal = false;
    Emission emission = Emission::none;
};

// The depth pass only needs the original vertex stage and rasterization.
struct AoState {
    static constexpr D3DRENDERSTATETYPE keys[]{
        D3DRS_CULLMODE,D3DRS_FILLMODE,D3DRS_SHADEMODE,D3DRS_CLIPPING,
        D3DRS_SCISSORTESTENABLE,D3DRS_DEPTHBIAS,D3DRS_SLOPESCALEDEPTHBIAS,D3DRS_ZFUNC
    };
    DWORD values[std::size(keys)]{};
    RECT scissor{};
    Com<IDirect3DVertexBuffer9> vb;
    Com<IDirect3DIndexBuffer9> ib;
    Com<IDirect3DVertexDeclaration9> decl;
    Com<IDirect3DVertexShader9> vs;
    UINT offset{}, stride{};
    float vertex[4*70];
    float control[4]{}; // receiver, emission
    IDirect3DPixelShader9* shader = nullptr;
    const AoMaterial* material = nullptr;
    bool capture(IDirect3DDevice9*,const AoMaterial&);
    HRESULT apply(IDirect3DDevice9*,const AoState*) const;
};

struct Gtao {
    struct Targets { TextureTarget depth, coverage, linear, normals, raw, visibility; } t;
    Com<IDirect3DPixelShader9> linearize, normals, horizons, denoise, compose, covered, coveredNormal, coveredVertex;
    std::vector<IndexedReplay> draws;
    std::vector<AoState> states;
    D3DMATRIX view{}, projection{};
    UINT width = 0, height = 0;
    unsigned idle_frames = 0;
    bool failed = false, receivers = false;
    void clear() { draws.clear(); states.clear(); failed = receivers = false; }
    bool pending() const { return receivers && !failed; }
    void record(IDirect3DDevice9*, std::string_view, std::string_view, IndexedReplay);
    HRESULT prepare(IDirect3DDevice9*, const D3DSURFACE_DESC&);
    HRESULT render(IDirect3DDevice9*, IDirect3DSurface9*, IDirect3DSurface9*, AoView mode);
};
}
