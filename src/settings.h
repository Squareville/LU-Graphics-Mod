#pragma once
#include "msaa.h"
#include "casters.h"
#include "lights.h"

namespace lu {
enum class AoView { normal, isolated, bypass, applied, coverage, fresnel, shadow, normals, casters, bounce, specular, reflection, lights };
inline bool diagnostic(AoView mode) {
    return mode == AoView::lights || mode == AoView::reflection || mode == AoView::specular || mode == AoView::bounce || mode == AoView::isolated || mode == AoView::applied || mode == AoView::coverage || mode == AoView::fresnel || mode == AoView::shadow || mode == AoView::normals || mode == AoView::casters;
}
struct Catalog;
struct SpecularSettings {
    bool enabled=false, debug=false;
    float strength=.25f, exponent=96;
};
struct ReflectionSettings {
    bool enabled=false, fullResolution=false;
    int debug=0, quality=2;
    float strength=.50f, grazing=.50f, plastic=.40f, polished=.10f, brushed=.55f, distance=40;
};
struct ShadowSettings {
    LightSettings lights;
    ReflectionSettings ssr;
    SpecularSettings specular;
    Categories groups;
    const Catalog* catalog=nullptr;
    bool enabled = false;
    bool pcss = false;
    bool receiverPlane = true;
    bool inspectorHotkey = true;
    float distance=160.f, frontendDistance=40.f;
    float coverage(int frontend) const { return frontend==1 ? frontendDistance : distance; }
};

struct Diagnostics {
    bool hotkeys=true, capture=false, emission=false, hideCircles=false;
    AoView view=AoView::normal;
    bool tracingAllowed() const { return capture || hotkeys; }
    bool needsReplay() const { return capture || hideCircles || view!=AoView::normal; }
};

struct Settings {
    D3DMULTISAMPLE_TYPE samples=D3DMULTISAMPLE_NONE;
    bool bloom=false;
    Diagnostics debug;
    bool gtao=false;
    ShadowSettings shadows;
    float bleed=0, aoStrength=.5f;

    bool needsReplay() const {
        return gtao || shadows.enabled || shadows.lights.enabled || shadows.ssr.enabled ||
               shadows.specular.enabled || debug.needsReplay();
    }
    bool active() const { return bloom || needsReplay() || samples!=D3DMULTISAMPLE_NONE; }
};

const Settings& startupSettings();
} // namespace lu
