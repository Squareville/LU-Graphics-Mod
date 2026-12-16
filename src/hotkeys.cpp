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

TraceAction Controls::update(const Settings& defaults) {
    const bool focused=gameFocused();
    auto pressed=[&](int key) { return ctrlPressed(key,focused,held[key]); };
    if (pressed('0')) {
        vanilla=!vanilla;
        if (vanilla) return TraceAction::stop;
    }
    if (vanilla || !defaults.debug.hotkeys) return TraceAction::none;
    TraceAction action=TraceAction::none;

    if (defaults.shadows.lights.enabled) {
        auto& lights=shadows.lights;
        if (pressed('L')) {
            if (keyDown(VK_SHIFT)) {
                try { lights.catalog->reload(); } catch (...) {}
            } else {
                showEmission=false;
                aoView=AoView::normal;
                lights.enabled=!lights.enabled;
            }
        }
        if (pressed('Y')) {
            showEmission=false;
            lights.debug=aoView==AoView::lights ? (lights.debug+1)%6 : 1;
            aoView=lights.debug ? AoView::lights : AoView::normal;
        }
    }
    if (defaults.shadows.ssr.enabled) {
        auto& ssr=shadows.ssr;
        if (pressed('R')) {
            showEmission=false;
            aoView=AoView::normal;
            ssr.enabled=!ssr.enabled;
        }
        if (pressed('T')) {
            showEmission=false;
            ssr.debug=aoView==AoView::reflection ? (ssr.debug+1)%7 : 1;
            aoView=ssr.debug ? AoView::reflection : AoView::normal;
        }
    }
    if (defaults.shadows.specular.enabled) {
        if (pressed('J')) {
            showEmission=false;
            aoView=aoView==AoView::specular ? AoView::normal : AoView::specular;
        }
        if (pressed('K')) {
            showEmission=false;
            aoView=AoView::normal;
            shadows.specular.enabled=!shadows.specular.enabled;
        }
    }
    if (defaults.bleed>0) {
        if (pressed('B')) {
            showEmission=false;
            aoView=AoView::normal;
            bleedEnabled=!bleedEnabled;
        }
        if (pressed('I')) {
            showEmission=false;
            aoView=aoView==AoView::bounce ? AoView::normal : AoView::bounce;
        }
    }
    if (pressed(VK_F12)) action=TraceAction::start;
    if (pressed(VK_F1))
        shadows.receiverPlane=!shadows.receiverPlane;
    if (pressed(VK_F2)) {
        showEmission=false;
        hideCircle=false;
        aoView=aoView==AoView::normals ? AoView::normal : AoView::normals;
    }
    if (pressed(VK_F4))
        shadows.pcss=!shadows.pcss;
    if (shadows.enabled && pressed(VK_F5)) {
        showEmission=false;
        hideCircle=false;
        aoView=aoView==AoView::shadow ? AoView::normal : AoView::shadow;
    }
    if (pressed(VK_F7)) {
        showEmission=false;
        hideCircle=false;
        aoView=aoView==AoView::casters ? AoView::normal : AoView::casters;
    }
    if (pressed(VK_F6)) {
        showEmission=false;
        aoView=AoView::normal;
        if (defaults.shadows.enabled) shadows.enabled=!shadows.enabled;
        else hideCircle=!hideCircle;
    }
    if (defaults.gtao && pressed(VK_F8)) {
        showEmission = false;
        aoView = aoView == AoView::applied ? AoView::coverage :
                        aoView == AoView::coverage ? AoView::fresnel :
                        aoView == AoView::fresnel ? AoView::normal : AoView::applied;
    }
    if (defaults.bloom && pressed(VK_F9)) {
        showEmission = !showEmission;
        aoView = AoView::normal;
    }
    if (defaults.gtao && pressed(VK_F10)) {
        showEmission = false;
        aoView = aoView == AoView::isolated ? AoView::normal : AoView::isolated;
    }
    if (defaults.gtao && pressed(VK_F11)) {
        showEmission = false;
        aoView = aoView == AoView::bypass ? AoView::normal : AoView::bypass;
    }
    return action;
}
} // namespace lu
