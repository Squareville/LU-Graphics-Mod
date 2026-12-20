#include "client_hook.h"
#include "environment.h"
#include "fov.h"
#include "settings.h"
#include <atomic>
#include <cstddef>

namespace lu::fov {
namespace {
// CAMERA_MAIN_GAME_D only. Other camera types have independent update slots.
struct Camera {
    std::byte prefix[0xf0];
    float right;
    std::byte gap[0x13c-0xf4];
    float horizontal,current,normal,aspect;
    std::byte padding[0x188-0x14c];
    unsigned targetLow,targetHigh;
    Point anchor;
    std::byte axes[0x1c0-0x19c];
    Point rightAxis;
    std::byte reserved[0x1d8-0x1cc];
    Zoom zoom;
    std::byte middle[0x268-0x1e4];
    Point previous;
    std::byte history[0x290-0x274];
    Point focus;
    std::byte tail[0x338-0x29c];
    float smooth;
};
static_assert(offsetof(Camera,anchor)==0x190);
static_assert(offsetof(Camera,previous)==0x268);
static_assert(offsetof(Camera,horizontal)==0x13c);
static_assert(offsetof(Camera,rightAxis)==0x1c0);
static_assert(offsetof(Camera,zoom)==0x1d8);
static_assert(offsetof(Camera,focus)==0x290);
static_assert(offsetof(Camera,smooth)==0x338);

using Update=void (__fastcall*)(Camera*,void*,float);
using Rebuild=void (__fastcall*)(Camera*,void*);
Update original=nullptr;
Rebuild rebuild=nullptr;
// startupSettings is immutable and lives for the process lifetime.
std::atomic<const Settings*> active{nullptr};

using Refresh=void (__fastcall*)(Camera*,void*);
Refresh refresh=nullptr;
struct GameplayFrame {
    Camera* camera;
    float lateral;
    ShoulderFrame shoulder{};
};
thread_local GameplayFrame* currentFrame=nullptr;

void __fastcall refreshTarget(Camera* c,void*) {
    refresh(c,nullptr);
    // Slot E0 runs before LU derives focus and performs its native probes.
    auto* frame=currentFrame;
    if (frame && frame->camera==c && (c->targetLow || c->targetHigh) && c->current==c->normal)
        frame->shoulder.begin(c->anchor,c->previous,c->rightAxis,frame->lateral);
}

void __fastcall update(Camera* c,void*,float dt) {
    const auto* settings=active.load();
    const auto view=projection(c->horizontal,c->current,c->normal,c->aspect,
                               settings ? settings->fovDegrees : 0,settings && settings->adjustDistance);
    static thread_local Camera* owner=nullptr;
    static thread_local ShoulderTransition slide;
    if (owner!=c) {
        owner=c;
        slide={};
    }
    // Advance once per update, before compensation or wall collision changes distance.
    GameplayFrame frame{c,0};
    if (settings && settings->usesShoulder() && c->current==c->normal)
        frame.lateral=slide.advance(c->zoom,settings->shoulderOffset,settings->shoulderThreshold,
                                    settings->shoulderTransition,dt);
    else slide={};
    auto* outer=currentFrame;
    currentFrame=frame.lateral ? &frame : nullptr;
    compensated(c->zoom,c->smooth,view.scale,[&]{ original(c,nullptr,dt); });
    currentFrame=outer;
    frame.shoulder.finish(c->anchor,c->previous,c->focus);
    if (settings) environment::cameraFocus(c->focus.x,c->focus.z,c->zoom.target);

    // Only rebuild when the projection changes. Leave the game's stored
    // FOV intact, including its shared FOV cache and scripted camera changes.
    static thread_local Camera* applied=nullptr;
    if (view.degrees==c->horizontal && applied!=c) return;
    if (c->current!=c->normal || !(c->aspect>0)) {
        applied=nullptr;
        return;
    }
    if (std::abs(c->right-extent(view.degrees))>0.00001f) {
        const float native=c->horizontal;
        c->horizontal=view.degrees;
        rebuild(c,nullptr);
        c->horizontal=native;
    }
    applied=view.degrees==c->horizontal ? nullptr : c;
}
} // namespace

void configure(const Settings* settings) {
    if (!settings || (!settings->fovDegrees && !settings->usesShoulder())) {
        active.store(nullptr);
        return;
    }
    if (settings->usesShoulder()) {
        static const bool installed=[] {
            auto base=clientBase();
            if (!base) return false;
            return replaceSlot(base,0x11c1bb8,0x738ed0,refresh,&refreshTarget);
        }();
        if (!installed && !settings->fovDegrees) {
            active.store(nullptr);
            return;
        }
    }
    static const bool installed=[] {
        auto base=clientBase();
        if (!base) return false;
        rebuild=reinterpret_cast<Rebuild>(base+0x737710);
        return replaceSlot(base,0x11c1b70,0x741240,original,&update);
    }();
    if (installed) active.store(settings);
}
} // namespace lu::fov
