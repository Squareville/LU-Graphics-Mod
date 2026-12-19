#include "client_hook.h"
#include "environment_probe.h"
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
    std::byte vertical[8];
    float nearClip;
    std::byte gap[0x13c-0x100];
    float horizontal,current,normal,aspect;
    std::byte padding[0x1c0-0x14c];
    Point rightAxis;
    std::byte reserved[0x1d8-0x1cc];
    Zoom zoom;
    std::byte middle[0x290-0x1e4];
    Point focus;
    std::byte tail[0x338-0x29c];
    float smooth;
};
static_assert(offsetof(Camera,nearClip)==0xfc);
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

using Orient=void (__fastcall*)(Camera*,void*,Point*,const Point*);
using Trace=void (__fastcall*)(Camera*,void*,const Point*,const Point*,Point*,bool*,bool*,unsigned);
Orient orient=nullptr;
Trace trace=nullptr;
thread_local float lateral=0;

void __fastcall shoulderView(Camera* c,void*,Point* eye,const Point* focus) {
    orient(c,nullptr,eye,focus);
    // Only the gameplay update passes this focus and a writable local eye.
    if (focus!=&c->focus || c->current!=c->normal) return;
    const float distance=lateral;
    if (!distance) return;
    *eye=shifted(*eye,c->rightAxis,distance,c->nearClip,[&](Point start,Point end,Point& hit) {
        bool blocked=false,soft=false;
        // Same collision mask as the native camera's backward probe.
        trace(c,nullptr,&start,&end,&hit,&blocked,&soft,0x04104543);
        return blocked;
    });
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
    if (settings && settings->usesShoulder() && c->current==c->normal)
        lateral=slide.advance(c->zoom,settings->shoulderOffset,settings->shoulderThreshold,
                              settings->shoulderTransition,dt);
    else slide={};
    compensated(c->zoom,c->smooth,view.scale,[&]{ original(c,nullptr,dt); });
    if (environment::file!=INVALID_HANDLE_VALUE) {
        environment::focusX=c->focus.x;
        environment::focusZ=c->focus.z;
        environment::zoom=c->zoom.target;
        environment::focusTime=GetTickCount64();
    }
    lateral=0;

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
    static const bool probe=[settings] { environment::install(settings && settings->lighting.ssr.environment); return true; }();
    (void)probe;
    if (!settings || (!settings->fovDegrees && !settings->usesShoulder())) {
        active.store(nullptr);
        return;
    }
    if (settings->usesShoulder()) {
        static const bool installed=[] {
            auto base=clientBase();
            if (!base) return false;
            trace=reinterpret_cast<Trace>(base+0x73a410);
            return replaceSlot(base,0x11c1b94,0x73b610,orient,&shoulderView);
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
