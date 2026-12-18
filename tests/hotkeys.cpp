#include "hotkeys.h"
#include "lod.h"
#include "keyboard.h"
#include <cstdio>

static bool focused=true, ctrl=true;
static int key;
bool lu::gameFocused() { return focused; }
bool lu::keyDown(int code) { return code==VK_CONTROL ? ctrl : code==key; }

#define CHECK(expr) do { if (!(expr)) { std::puts(#expr); return 1; } } while (0)
// Rank 3 Knight gear switches at 25 and 50 units. The client applies
// the camera's skew to the projected distance before testing each range.
static int __fastcall knight(void* data,void*,const lu::lod::Camera* camera,const void* node) {
    if (data!=node || camera->prefix[0x60]!=std::byte{1}) return -1;
    float distance=*static_cast<const float*>(node)*camera->skew;
    return distance<25 ? 0 : distance<50 ? 1 : 2;
}

int main() {
    using namespace lu;
    Settings defaults;
    CHECK(!defaults.active());
    defaults.lodDistance=400;
    CHECK(defaults.active() && !defaults.needsRenderer());
    lod::Camera camera{};
    camera.prefix[0x60]=std::byte{1};
    camera.skew=1;
    auto level=[&](float distance,unsigned percent) {
        return lod::select(knight,&distance,&camera,&distance,100.f/percent);
    };
    CHECK(level(99,400)==0 && level(100,400)==1 && level(199,400)==1 && level(200,400)==2);
    CHECK(level(25,100)==1 && level(50,100)==2 && level(5,10)==2 && level(249,1000)==0);
    CHECK(camera.skew==1);
    camera.skew=2;
    CHECK(level(50,400)==1 && level(50,400)==1 && camera.skew==2);
    defaults.debug.view.mode=RenderView::casters;
    CHECK(defaults.active() && defaults.needsReplay());
    Controls inspector(defaults);
    defaults.debug.view.mode=RenderView::normal;
    CHECK(inspector.view.mode==RenderView::casters);
    defaults.samples=D3DMULTISAMPLE_2_SAMPLES;
    CHECK(defaults.active() && !defaults.needsReplay());
    defaults.lighting.ssr.enabled=defaults.lighting.lights.enabled=true;
    defaults.lighting.shadows.enabled=true;
    defaults.lighting.gtao.colorBleed=.75f;
    defaults.bloom.enabled=defaults.lighting.gtao.enabled=true;
    Controls controls(defaults);
    auto frame=[&](int k) { key=k; return controls.update(defaults); };
    auto tap=[&](int k) { frame(0); return frame(k); };

    CHECK(!defaults.debug.hotkeys && !defaults.debug.tracingAllowed());
    CHECK(!defaults.lighting.shadows.inspectorHotkey);
    tap('T');
    tap('Y');
    tap(VK_F9);
    tap('R');
    tap('L');
    CHECK(controls.view.mode==RenderView::normal && !controls.showEmission);
    CHECK(controls.lighting.ssr.enabled && controls.lighting.lights.enabled);
    CHECK(tap(VK_F12)==TraceAction::none);
    CHECK(controls.lodDistance(defaults)==400);
    CHECK(tap('0')==TraceAction::stop && controls.vanilla);
    CHECK(controls.lodDistance(defaults)==100);
    tap('0');
    CHECK(!controls.vanilla && controls.lodDistance(defaults)==400);

    defaults.debug.hotkeys=true;
    CHECK(defaults.debug.tracingAllowed());
    focused=false;
    tap('R');
    CHECK(controls.lighting.ssr.enabled);
    focused=true;
    ctrl=false;
    tap('R');
    ctrl=true;
    frame('R');
    CHECK(controls.lighting.ssr.enabled);
    tap('R');
    frame('R');
    CHECK(!controls.lighting.ssr.enabled && defaults.lighting.ssr.enabled);
    tap('R');
    CHECK(controls.lighting.ssr.enabled);
    for (unsigned i=1;i<=6;++i) {
        tap('T');
        CHECK(controls.view.mode==RenderView::ssr && controls.view.index==i);
    }
    tap('T');
    CHECK(controls.view.mode==RenderView::normal);
    for (unsigned i=1;i<=5;++i) {
        tap('Y');
        CHECK(controls.view.mode==RenderView::lights && controls.view.index==i);
    }
    tap('Y');
    CHECK(controls.view.mode==RenderView::normal);
    tap('L');
    tap('Y');
    CHECK(!controls.lighting.lights.enabled && controls.forScene(false).effects.lights.enabled);
    const auto frontend=controls.forScene(true);
    CHECK(frontend.view.mode==RenderView::normal && !frontend.view.index && !frontend.effects.lights.enabled);
    CHECK(controls.view.mode==RenderView::lights && controls.view.index==1);
    tap('T');
    CHECK(controls.view.index==1 && !controls.forScene(false).effects.shadows.enabled);
    tap('B');
    CHECK(!controls.forScene(false).effects.gtao.colorBleed && controls.view.index==0);
    tap('I');
    const auto bounce=controls.forScene(false);
    CHECK(bounce.effects.gtao.colorBleed==.75f && bounce.effects.shadows.enabled);
    CHECK(!bounce.effects.ssr.enabled && controls.lighting.ssr.enabled);
    tap(VK_F11);
    CHECK(controls.view.mode==RenderView::skipGtao && controls.forScene(false).effects.ssr.enabled);
    tap(VK_F9);
    CHECK(controls.showEmission);
    tap(VK_F10);
    CHECK(!controls.showEmission && controls.view.mode==RenderView::gtaoOnly);
    CHECK(tap(VK_F12)==TraceAction::start);
    CHECK(frame(VK_F12)==TraceAction::none);
    CHECK(tap('0')==TraceAction::stop && controls.vanilla);
    CHECK(tap(VK_F12)==TraceAction::none);
    defaults.debug.hotkeys=false;
    tap('0');
    CHECK(!controls.vanilla);
    tap('R');
    CHECK(controls.lighting.ssr.enabled && tap(VK_F12)==TraceAction::none);
    bool previous=false;
    key='P';
    CHECK(!inspectorPressed(false,previous));
    CHECK(inspectorPressed(true,previous));
    CHECK(!inspectorPressed(true,previous));
}
