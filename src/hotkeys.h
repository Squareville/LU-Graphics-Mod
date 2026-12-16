#pragma once
#include "settings.h"
#include <array>

namespace lu {
enum class TraceAction { none, start, stop };

struct Controls {
    explicit Controls(const Settings& defaults)
        : showEmission(defaults.debug.emission), hideCircle(defaults.debug.hideCircles),
          shadows(defaults.shadows), aoView(defaults.debug.view) {}

    bool vanilla=false, showEmission, hideCircle;
    ShadowSettings shadows;
    bool bleedEnabled=true;
    AoView aoView;
    std::array<bool,256> held{};

    TraceAction update(const Settings& defaults);
};

bool inspectorPressed(bool enabled, bool& previous);
} // namespace lu
