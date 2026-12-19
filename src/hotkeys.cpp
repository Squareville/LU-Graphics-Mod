#include "hotkeys.h"
#include "keyboard.h"

namespace lu {
static bool ctrlPressed(int key, bool enabled, bool& previous) {
    const bool down=enabled && keyDown(key);
    const bool trigger=down && !previous && keyDown(VK_CONTROL);
    previous=down;
    return trigger;
}

// Picking must use the cursor and scene from the inspector pass.
bool inspectorPressed(bool enabled, bool& previous) {
    return ctrlPressed('P',enabled,previous);
}

// Derive a temporary copy so a preview or character select cannot change
// the toggles that should resume on the next normal gameplay frame.
SceneLighting Controls::forScene(bool frontend) const {
    SceneLighting scene{lighting,view};
    auto& effects=scene.effects;
    if (frontend) {
        effects.lights={};
        if (scene.view.mode==RenderView::lights) scene.view={};
    }
    auto& mode=scene.view.mode;
    if (!effects.gtao.enabled && mode==RenderView::normal) mode=RenderView::skipGtao;
    if (!bleedEnabled && mode!=RenderView::colorBleed) effects.gtao.colorBleed=0;
    if (diagnostic(mode)) {
        effects.lights.enabled=mode==RenderView::lights;
        effects.ssr.environment=mode==RenderView::environment;
        effects.ssr.enabled=mode==RenderView::ssr;
        effects.shadows.enabled=mode==RenderView::shadow ||
            (mode==RenderView::colorBleed && effects.shadows.enabled);
    }
    if (showEmission) effects.shadows.enabled=false;
    return scene;
}

TraceAction Controls::update(const Settings& defaults) {
    const bool focused=gameFocused();
    auto pressed=[&](int key) { return ctrlPressed(key,focused,held[key]); };
    if (pressed('0')) {
        vanilla=!vanilla;
        if (vanilla) return TraceAction::stop;
    }
    if (vanilla || !defaults.debug.hotkeys) return TraceAction::none;
    TraceAction action=TraceAction::none;

    if (defaults.lighting.lights.enabled) {
        auto& lights=lighting.lights;
        if (pressed('L')) {
            if (keyDown(VK_SHIFT)) {
                try { lights.catalog->reload(); } catch (...) {}
            } else {
                showEmission=false;
                view={RenderView::normal};
                lights.enabled=!lights.enabled;
            }
        }
        if (pressed('Y')) {
            showEmission=false;
            view.cycle(RenderView::lights,ViewSelection::lightCount);
        }
    }
    if (defaults.lighting.ssr.environment && pressed('E')) {
        if (keyDown(VK_SHIFT)) {
            view={view.mode==RenderView::environment ? RenderView::normal : RenderView::environment};
        } else {
            lighting.ssr.environment=!lighting.ssr.environment;
            view={};
        }
        showEmission=false;
    }
    if (defaults.lighting.ssr.enabled) {
        auto& ssr=lighting.ssr;
        if (pressed('R')) {
            showEmission=false;
            view={RenderView::normal};
            ssr.enabled=!ssr.enabled;
        }
        if (pressed('T')) {
            showEmission=false;
            view.cycle(RenderView::ssr,ViewSelection::ssrCount);
        }
    }
    if (defaults.lighting.specular.enabled) {
        if (pressed('J')) {
            showEmission=false;
            view={view.mode==RenderView::specular ? RenderView::normal : RenderView::specular};
        }
        if (pressed('K')) {
            showEmission=false;
            view={RenderView::normal};
            lighting.specular.enabled=!lighting.specular.enabled;
        }
    }
    if (defaults.lighting.gtao.colorBleed>0) {
        if (pressed('B')) {
            showEmission=false;
            view={RenderView::normal};
            bleedEnabled=!bleedEnabled;
        }
        if (pressed('I')) {
            showEmission=false;
            view={view.mode==RenderView::colorBleed ? RenderView::normal : RenderView::colorBleed};
        }
    }
    if (pressed(VK_F12)) action=TraceAction::start;
    if (pressed(VK_F1))
        lighting.shadows.receiverPlane=!lighting.shadows.receiverPlane;
    if (pressed(VK_F2)) {
        showEmission=false;
        hideCircle=false;
        view={view.mode==RenderView::normals ? RenderView::normal : RenderView::normals};
    }
    if (pressed(VK_F4))
        lighting.shadows.pcss=!lighting.shadows.pcss;
    if (lighting.shadows.enabled && pressed(VK_F5)) {
        showEmission=false;
        hideCircle=false;
        view={view.mode==RenderView::shadow ? RenderView::normal : RenderView::shadow};
    }
    if (pressed(VK_F7)) {
        showEmission=false;
        hideCircle=false;
        view={view.mode==RenderView::casters ? RenderView::normal : RenderView::casters};
    }
    if (pressed(VK_F6)) {
        showEmission=false;
        view={RenderView::normal};
        if (defaults.lighting.shadows.enabled) lighting.shadows.enabled=!lighting.shadows.enabled;
        else hideCircle=!hideCircle;
    }
    if (defaults.lighting.gtao.enabled && pressed(VK_F8)) {
        showEmission = false;
        view={view.mode == RenderView::gtaoApplied ? RenderView::coverage :
                        view.mode == RenderView::coverage ? RenderView::fresnel :
                        view.mode == RenderView::fresnel ? RenderView::normal : RenderView::gtaoApplied};
    }
    if (defaults.bloom.enabled && pressed(VK_F9)) {
        showEmission = !showEmission;
        view={RenderView::normal};
    }
    if (defaults.lighting.gtao.enabled && pressed(VK_F10)) {
        showEmission = false;
        view={view.mode == RenderView::gtaoOnly ? RenderView::normal : RenderView::gtaoOnly};
    }
    if (defaults.lighting.gtao.enabled && pressed(VK_F11)) {
        showEmission = false;
        view={view.mode == RenderView::skipGtao ? RenderView::normal : RenderView::skipGtao};
    }
    return action;
}
} // namespace lu
