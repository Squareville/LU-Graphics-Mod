#pragma once
#include "msaa.h"
#include "casters.h"
#include "lights.h"

namespace lu {
// Values are part of the draw trace format.
enum class RenderView {
    normal=0, gtaoOnly=1, skipGtao=2, gtaoApplied=3, coverage=4, fresnel=5,
    shadow=6, normals=7, casters=8, colorBleed=9, specular=10, ssr=11, lights=12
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
        return gtao.enabled || shadows.enabled || specular.enabled || ssr.enabled || lights.enabled;
    }
};

struct Diagnostics {
    bool hotkeys=false, capture=false, emission=false, hideCircles=false;
    ViewSelection view;
    bool tracingAllowed() const { return capture || hotkeys; }
    bool needsReplay() const { return capture || hideCircles || view.mode!=RenderView::normal; }
};

struct VignetteSettings {
    bool enabled=false;
    float strength=.25f, radius=.75f, softness=.60f;

    bool active() const { return enabled && strength>0; }
};

struct Settings {
    VignetteSettings vignette;
    float bokehRadius=0;
    D3DMULTISAMPLE_TYPE samples=D3DMULTISAMPLE_NONE;
    BloomSettings bloom;
    Diagnostics debug;
    LightingSettings lighting;

    bool needsReplay() const { return lighting.enabled() || debug.needsReplay(); }
    bool needsRenderer() const { return bokehRadius>0 || vignette.active() || bloom.enabled || needsReplay(); }
    bool active() const { return needsRenderer() || samples!=D3DMULTISAMPLE_NONE; }
};

const Settings& startupSettings();
} // namespace lu
