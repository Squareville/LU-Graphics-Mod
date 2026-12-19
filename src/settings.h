#pragma once
#include "msaa.h"
#include "casters.h"
#include "lights.h"

namespace lu {
// Values are part of the draw trace format.
enum class RenderView {
    normal=0, gtaoOnly=1, skipGtao=2, gtaoApplied=3, coverage=4, fresnel=5,
    shadow=6, normals=7, casters=8, colorBleed=9, specular=10, ssr=11, lights=12, environment=13
};

constexpr bool diagnostic(RenderView mode) {
    return mode!=RenderView::normal && mode!=RenderView::skipGtao;
}

struct ViewSelection {
    RenderView mode=RenderView::normal;
    unsigned index=0;
    static constexpr unsigned ssrCount=6, lightCount=5;

    void cycle(RenderView next,unsigned count) {
        index=mode==next ? (index+1)%(count+1) : 1;
        mode=index ? next : RenderView::normal;
    }
};

struct BloomSettings {
    bool enabled=false;
    float radius=1, intensity=1;
};
struct GtaoSettings {
    bool enabled=false;
    float strength=.5f, colorBleed=0, radius=1.3f;
};
struct Catalog;
struct SpecularSettings {
    bool enabled=false;
    float strength=.25f, exponent=96;
};
struct ReflectionSettings {
    bool enabled=false, fullResolution=false;
    bool environment=false, charactersOnly=true;
    float environmentStrength=.5f, pbrPlastic=.20f;
    bool active() const { return enabled || environment; }
    int quality=2;
    float strength=.50f, grazing=.50f, plastic=.40f, polished=.10f, brushed=.55f, distance=40;
};
struct ShadowSettings {
    Categories groups;
    const Catalog* catalog=nullptr;
    bool enabled = false;
    bool pcss = false;
    bool receiverPlane = true;
    bool inspectorHotkey = false;
    float distance=160.f, frontendDistance=40.f;
    float coverage(int frontend) const { return frontend==1 ? frontendDistance : distance; }
};

struct LightingSettings {
    GtaoSettings gtao;
    ShadowSettings shadows;
    SpecularSettings specular;
    ReflectionSettings ssr;
    LightSettings lights;

    bool enabled() const {
        return gtao.enabled || shadows.enabled || specular.enabled || ssr.active() || lights.enabled;
    }
};

struct Diagnostics {
    bool hotkeys=false, capture=false, emission=false, hideCircles=false;
    ViewSelection view;
    bool tracingAllowed() const { return capture || hotkeys; }
    bool needsReplay() const { return capture || hideCircles || view.mode!=RenderView::normal; }
};

struct CameraSettings {
    float vignette=0, radius=.75f, softness=.60f;
    float aberration=0, grain=0, grainSize=1;

    bool active() const { return vignette>0 || aberration>0 || grain>0; }
};

struct Settings {
    unsigned lodDistance=100;
    unsigned fovDegrees=0;
    bool adjustDistance=true;
    bool shoulderEnabled=false;
    float shoulderOffset=2;
    float shoulderThreshold=.15f;
    float shoulderTransition=.65f;
    CameraSettings camera;
    float bokehRadius=0;
    D3DMULTISAMPLE_TYPE samples=D3DMULTISAMPLE_NONE;
    BloomSettings bloom;
    Diagnostics debug;
    LightingSettings lighting;

    bool needsReplay() const { return lighting.enabled() || debug.needsReplay(); }
    bool needsWorld() const { return camera.active() || bloom.enabled || needsReplay(); }
    bool needsRenderer() const { return bokehRadius>0 || needsWorld(); }
    bool usesShoulder() const { return shoulderEnabled && shoulderOffset!=0; }
    bool active() const { return usesShoulder() || fovDegrees!=0 || lodDistance!=100 || needsRenderer() || samples!=D3DMULTISAMPLE_NONE; }
};

const Settings& startupSettings();
} // namespace lu
