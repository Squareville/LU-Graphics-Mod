#pragma once
#include "geometry.h"
#include "settings.h"

namespace lu {
bool glossDigest(IDirect3DTexture9* t,const D3DSURFACE_DESC& desc,BYTE (&digest)[32]);
bool stockMinifigGloss(IDirect3DBaseTexture9* texture);

struct Lighting {
    GeometryReplay geometry;
    struct Targets { TextureTarget depth, coverage, linear, normals, raw, rim, shadowMask, scene;
        std::array<TextureTarget,7> hierarchy;
        TextureTarget reflections, reflectionScratch, hitDistance;
    } t;
    std::array<Com<IDirect3DPixelShader9>,7> reflectionMasks;
    Com<IDirect3DPixelShader9> reduceDepth, traceRays, blurReflection, composeReflection;
    HRESULT reflectScene(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*);
    std::array<Com<IDirect3DPixelShader9>,12> pointShaders,areaShaders;
    Com<IDirect3DTexture9> ltc[2];
    HRESULT addLocalLights(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*);
    ShadowSettings shadowSettings;
    bool pickDown=false;
    bool stencilAvailable = false;
    TextureTarget shadowMap, shadowColor;
    Com<IDirect3DPixelShader9> shadowShader, softShadowShader, normalDebug;
    std::array<Com<IDirect3DPixelShader9>,6> receiverShaders;
    HRESULT blendReceivers(IDirect3DDevice9*, IDirect3DSurface9*, IDirect3DSurface9*, const float*);
    struct ShadowReport {
        HRESULT result=E_PENDING;
        float sun[3]{};
        bool found=false;
    } report;
    bool shadows = false;
    HRESULT projectShadows(IDirect3DDevice9*, IDirect3DSurface9*, IDirect3DSurface9*, bool, bool);
    float bleed=0, aoStrength=.5f;
    Com<IDirect3DPixelShader9> bounce, filterBounce, surfaceBounce;
    Com<IDirect3DPixelShader9> casterDebug, specularShader, mappedHighlight;
    HRESULT addSpecular(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*,bool);
    Com<IDirect3DPixelShader9> linearize, normals, horizons, denoise, compose, covered, coveredCutout, coveredNormal, coveredVertex, coveredUnlit, coveredUnlitTexture;
    std::array<Com<IDirect3DPixelShader9>,size_t(Rim::count)> rimShaders;
    unsigned idle_frames = 0;
    HRESULT prepare(IDirect3DDevice9*, const D3DSURFACE_DESC&, bool onlyShadow);
    HRESULT render(IDirect3DDevice9*, IDirect3DSurface9*, IDirect3DSurface9*, AoView mode);
};
}
