#pragma once
#include "passes.h"
#include "ownership.h"
#include "lights.h"
#include <vector>
#include <string_view>

namespace lu {
enum class Emission { none, uniform, vertex, unlitColor, unlitTexture };
enum class Rim { none, brick, vertex, texture, tinted, decal, count };
// Shader evidence only. Skinned includes animated props and item ownership is unknown.
enum class Caster { other, skinned, item };
enum class Metal { none, polished2, polished3, brushed4 }; // TEXCOORD carrying world normal
enum class PlasticReplay { automatic, plain, dualUV };
struct ReplayMaterial {
    std::string_view ps, vs;
    int clip, light;
    Caster caster;
    bool receiver, world_normal = false;
    Emission emission = Emission::none;
    Rim rim = Rim::none;
    int terrain = -1, pigment = -1;
    DWORD sampler = 0; // Verified color sampler slot, zero if unknown.
    int specular=-1;
    bool ambient=true, darkSampler=false;
    Metal metal=Metal::none;
    PlasticReplay plastic=PlasticReplay::automatic;
    // Stock terraindiffuse.fxo vertex programs. The terrain scale register
    // above is also present on ordinary brick and skinned materials.
    bool terrainSurface =
        vs=="cfcc2defb514ef53b923a0e5a128f655836f48ede3b7319e034fab1fcc3d6bd6" ||
        vs=="ccc8c30b701a03f1b7482d257d4b46036ba2a828765ea6390669f9329b2bc2df" ||
        vs=="91fb2b251a8fdba9e0f5b3ef033e3ee878f44bc77256d5831395bc12141deb3a" ||
        vs=="a260feb4846e2b1a26d900a525e1a26f85f1aa00a230b45b15f876786bb0675d";
    bool receives(const LocalLight& source) const {
        // Some Basic pairs have no light register and no emission annotation.
        bool unlit=light<0 || emission==Emission::unlitColor || emission==Emission::unlitTexture;
        return (!terrainSurface || source.affectTerrain) && (!unlit || source.unlit);
    }
    bool reflective() const { return specular>=0 || metal!=Metal::none || plastic!=PlasticReplay::automatic; }
};

const ReplayMaterial* lookupMaterial(std::string_view ps, std::string_view vs);
bool modelOrigin(IDirect3DDevice9*, int clip, float* xyz,D3DMATRIX* matrix=nullptr);

// Fixed for a scene. Capture only the attributes needed by enabled passes.
struct CaptureOptions {
    bool rim=false, specular=false, reflections=false, lights=false, casters=false, characterProbes=false;
};

// Cutouts and textured unlit receivers share the replay color sampler.
struct ReplayState {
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
    float control[4]{}; // receiver, emission, terrain, vertex-weighted emission
    Rim rim = Rim::none;
    float pigment[4]{}, fog[4]{0,1,0,0};
    Com<IDirect3DBaseTexture9> color;
    DWORD sampler[D3DSAMP_SRGBTEXTURE]{};
    bool cutout=false, selected=false, equipment=false;
    Group group=Group::other;
    Owners owners;
    const char* rule="material";
    bool usesColor() const { return cutout || material->emission==Emission::unlitTexture; }
    Com<IDirect3DBaseTexture9> specularMap;
    DWORD specularSampler[D3DSAMP_SRGBTEXTURE]{};
    float fill[4]{}; // weighted environment RGB and fog validity
    Rim localLightRim=Rim::none;
    float localLightGloss=0;
    float reflection=0;
    void captureLighting(IDirect3DDevice9*,const CaptureOptions&);
    IDirect3DPixelShader9* shader = nullptr;
    const ReplayMaterial* material = nullptr;
    bool capture(IDirect3DDevice9*,const ReplayMaterial&,const CaptureOptions&);
    HRESULT bindGloss(IDirect3DDevice9*,const ReplayState*) const;
    HRESULT apply(IDirect3DDevice9*,const ReplayState*) const;
};

struct GeometryReplay {
    CaptureOptions options;
    const Catalog* catalog=nullptr;
    std::vector<std::pair<BufferKey,size_t>> bindings;
    BrickMotion bricks;
    std::vector<IndexedReplay> draws;
    std::vector<ReplayState> states;
    D3DMATRIX view{}, projection{};
    UINT width = 0, height = 0;
    bool failed = false, receivers = false;
    void clear() { draws.clear(); states.clear(); failed = receivers = false; }
    bool pending(bool classify=false) const { return !failed && (classify ? !draws.empty() : receivers); }
    void record(IDirect3DDevice9*, std::string_view, std::string_view, IndexedReplay);
    void classify(const Categories&);
};
} // namespace lu
