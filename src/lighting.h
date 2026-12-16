#pragma once
#include "lighting_passes.h"

namespace lu {
struct Lighting {
    GeometryReplay geometry;
    ShadowSettings shadowSettings;
    bool shadows=false;
    SurfacePass surfaces;
    ShadowPass shadow;
    SpecularPass specular;
    LocalLightPass local;
    GtaoPass gtao;
    ReflectionPass reflections;

    void present();
    HRESULT render(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*,AoView);
private:
    LightingTargets targets;
    unsigned idle_frames=0;
    void releaseTargets();
    HRESULT prepareTargets(IDirect3DDevice9*,const D3DSURFACE_DESC&,bool coverageOnly);
};
} // namespace lu
