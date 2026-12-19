#pragma once
#include "settings.h"
#include <array>

namespace lu {
enum class TraceAction { none, start, stop };

struct SceneLighting {
    LightingSettings effects;
    ViewSelection view;
};

struct Controls {
    explicit Controls(const Settings& defaults)
        : showEmission(defaults.debug.emission), hideCircle(defaults.debug.hideCircles),
          lighting(defaults.lighting), view(defaults.debug.view) {}

    bool vanilla=false, showEmission, hideCircle;
    LightingSettings lighting;
    bool bleedEnabled=true;
    ViewSelection view;
    std::array<bool,256> held{};

    bool probesActive() const { return !vanilla && (lighting.ssr.environment || view.mode==RenderView::environment); }
    unsigned lodDistance(const Settings& defaults) const { return vanilla ? 100 : defaults.lodDistance; }
    SceneLighting forScene(bool frontend) const;
    TraceAction update(const Settings& defaults);
};

bool inspectorPressed(bool enabled, bool& previous);
} // namespace lu
