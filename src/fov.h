#pragma once
#include <cmath>
#include <algorithm>

namespace lu { struct Settings; }
namespace lu::fov {
void configure(const Settings* settings);

inline float extent(float degrees) {
    return std::tan(degrees*0.00872664626f); // radians per half-degree
}

struct Projection {
    float degrees;
    float scale;
};

inline Projection projection(float horizontal,float current,float normal,float aspect,
                             unsigned requested,bool adjust) {
    // LU scales the configured angle relative to a 5:4 viewport.
    const float target=requested*(aspect/1.25f);
    if (!requested || requested==normal || current!=normal || !(normal>0 && horizontal>=5 && horizontal<=170 &&
                                           target>=5 && target<=170))
        return {horizontal,1};
    return {target,adjust ? extent(horizontal)/extent(target) : 1.f};
}

struct Zoom {
    float target,minimum,maximum;
};

struct Point { float x,y,z; };

struct ShoulderTransition {
    float phase=0;

    float advance(Zoom zoom,float offset,float threshold,float seconds,float dt) {
        if (!offset || !(zoom.maximum>zoom.minimum && zoom.minimum>0 && zoom.target>0)) {
            phase=0;
            return 0;
        }
        // Wheel zoom selects the destination. Reversing retraces the same easing curve.
        const bool close=zoom.target<=zoom.minimum+threshold*(zoom.maximum-zoom.minimum);
        if (seconds==0) phase=close ? 1.f : 0.f;
        else if (dt>0) phase=std::clamp(phase+(close ? dt : -dt)/seconds,0.f,1.f);
        return std::clamp(offset,-zoom.minimum,zoom.minimum)*phase*phase*(3-2*phase);
    }
};

// LU copies the refreshed anchor to focus, traces from the anchor plus height,
// then saves the anchor as history. Translate both samples so the movement
// detector sees player motion only, even during a slide or a camera turn.
struct ShoulderFrame {
    Point player{};
    bool shifted=false;

    void begin(Point& anchor,Point& previous,Point right,float distance) {
        if (shifted || !distance) return;
        const float length=std::hypot(right.x,right.z);
        if (!(length>0) || !std::isfinite(length)) return;
        player=anchor;
        const float dx=right.x/length*distance, dz=right.z/length*distance;
        anchor.x+=dx;
        anchor.z+=dz;
        previous.x+=dx;
        previous.z+=dz;
        shifted=true;
    }

    void finish(Point& anchor,Point& previous,Point& focus) {
        if (!shifted) return;
        // Preserve the native eye and focus height. Restore exact coordinates
        // for the next frame and for the environment selector.
        previous=anchor=player;
        focus.x=player.x;
        focus.z=player.z;
        shifted=false;
    }
};

template<class Update>
void compensated(Zoom& zoom,float& smooth,float scale,Update update) {
    if (scale==1.f) return update();
    const auto saved=zoom;
    const float previous=smooth;
    zoom={saved.target*scale,saved.minimum*scale,saved.maximum*scale};
    smooth*=scale;
    const float start=zoom.target, filtered=smooth;
    update();
    // Retain scroll and smoothing changes in native units between updates.
    zoom={zoom.target==start ? saved.target : zoom.target/scale,saved.minimum,saved.maximum};
    smooth=smooth==filtered ? previous : smooth/scale;
}
} // namespace lu::fov
