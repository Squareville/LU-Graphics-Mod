#pragma once
#include "geometry.h"
#include "settings.h"

namespace lu {
bool glossDigest(IDirect3DTexture9* t,const D3DSURFACE_DESC& desc,BYTE (&digest)[32]);
bool stockMinifigGloss(IDirect3DBaseTexture9* texture);

// Full-resolution surfaces shared by multiple passes. GTAO finishes reading
// raw visibility before SSR reuses the same RGBA8 target for material masks.
struct LightingTargets {
    TextureTarget depth, coverage, linear, raw, rim, scene, visibility;
};

// Borrowed for one replay. Passes own their shaders and private textures.
struct LightingFrame {
    IDirect3DDevice9* device;
    IDirect3DSurface9* color;
    IDirect3DSurface9* depth;
    GeometryReplay& geometry;
    LightingTargets& targets;
    const LightingSettings& settings;
    ViewSelection selection;

    bool needsRim() const {
        return selection.mode==RenderView::normal || selection.mode==RenderView::fresnel;
    }
    HRESULT resolveScene() const;
};

struct SurfacePass {
    Com<IDirect3DPixelShader9> linearize, normalDebug, casterDebug;
    Com<IDirect3DPixelShader9> covered, coveredCutout, coveredNormal, coveredVertex, coveredUnlit, coveredUnlitTexture;
    std::array<Com<IDirect3DPixelShader9>,size_t(Rim::count)> rimShaders;
    bool pickDown=false;
    HRESULT prepare(const LightingFrame&,bool classify,bool coverageOnly);
    HRESULT inspect(const LightingFrame&);
    HRESULT render(const LightingFrame&,bool skipAmbient,bool& mrt);
    HRESULT linearDepth(const LightingFrame&);
};

struct ShadowPass {
    bool stencilAvailable=false;
    void releaseTargets() { shadowMask={}; }
    TextureTarget shadowMap, shadowColor, shadowMask;
    Com<IDirect3DPixelShader9> shadowShader, softShadowShader;
    std::array<Com<IDirect3DPixelShader9>,6> receiverShaders;
    Com<IDirect3DVertexShader9> mailboxVS;
    Com<IDirect3DVertexDeclaration9> mailboxLayout;
    struct ShadowReport {
        std::vector<uint64_t> independent;
        HRESULT result=E_PENDING;
        float sun[3]{};
        bool found=false;
        D3DMATRIX viewToShadow{};
        bool mapDrawn=false;
    } report;
    HRESULT render(const LightingFrame&,IDirect3DPixelShader9* coverageShader,bool multisampled);
    HRESULT blendReceivers(const LightingFrame&,const float*);
};

struct SpecularPass {
    Com<IDirect3DPixelShader9> specularShader, mappedHighlight;
    HRESULT render(const LightingFrame&);
};

struct LocalLightPass {
    std::array<Com<IDirect3DPixelShader9>,12> punctualShaders,areaShaders;
    Com<IDirect3DTexture9> ltc[2];
    HRESULT render(const LightingFrame&);
};

struct GtaoPass {
    Com<IDirect3DPixelShader9> normals, horizons, denoise, compose;
    Com<IDirect3DPixelShader9> bounce, filterBounce, surfaceBounce;
    HRESULT prepare(const LightingFrame&);
    bool resolveBounce(const LightingFrame&);
    HRESULT render(const LightingFrame&,bool mrt,bool useBounce);
};

inline float reflectionMaskAlpha(Metal metal,Group group,const ReflectionSettings& s) {
    // Reserve 101..103 between plastic and metal for standard SSR in a mixed frame.
    if (s.environment && s.charactersOnly && group!=Group::characters)
        return (metal==Metal::none ? 101.f : metal==Metal::brushed4 ? 103.f : 102.f)/255.f;
    float rough=metal==Metal::none ? (s.environment ? s.pbrPlastic : s.plastic) : metal==Metal::brushed4 ? s.brushed : s.polished;
    return (rough*100.f+(metal==Metal::none ? 0.f : 128.f))/255.f;
}
HRESULT bindBrdf(IDirect3DDevice9*,Com<IDirect3DTexture9>&,DWORD);

struct ReflectionPass {
    bool prepareEnvironment(IDirect3DDevice9*);
    Com<IDirect3DTexture9> brdf;
    Com<IDirect3DPixelShader9> environmentShader;
    HRESULT environment(const LightingFrame&,const float* trace=nullptr);
    void releaseTargets() { targets={}; }
    static constexpr size_t hierarchyLevels=7;
    struct Targets {
        std::array<TextureTarget,hierarchyLevels> hierarchy;
        TextureTarget reflections, reflectionScratch, hitDistance;
    } targets;
    std::array<Com<IDirect3DPixelShader9>,7> reflectionMasks;
    Com<IDirect3DPixelShader9> reduceDepth, traceRays, blurReflection, composeReflection;
    HRESULT render(const LightingFrame&);
};
} // namespace lu
