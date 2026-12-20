#include "hotkeys.h"
#include "../shared/scene_features.h"
#include "lod.h"
#include "fov.h"
#include "keyboard.h"
#include <cstdio>

static bool focused=true, ctrl=true, shift=false;
static int key;
bool lu::gameFocused() { return focused; }
bool lu::keyDown(int code) { return code==VK_CONTROL ? ctrl : code==VK_SHIFT ? shift : code==key; }

#define CHECK(expr) do { if (!(expr)) { std::puts(#expr); return 1; } } while (0)
// Rank 3 Knight gear switches at 25 and 50 units. The client applies
// the camera's skew to the projected distance before testing each range.
static int __fastcall knight(void* data,void*,const lu::lod::Camera* camera,const void* node) {
    if (data!=node || camera->prefix[0x60]!=std::byte{1}) return -1;
    float distance=*static_cast<const float*>(node)*camera->skew;
    return distance<25 ? 0 : distance<50 ? 1 : 2;
}

static int testGameplayCamera() {
    using namespace lu;
    Settings defaults;
    CHECK(!defaults.active());
    defaults.bokehRadius=1;
    CHECK(defaults.needsRenderer() && !defaults.needsWorld());
    defaults.bokehRadius=0;
    defaults.fovDegrees=60;
    CHECK(defaults.active() && !defaults.needsRenderer());
    defaults.fovDegrees=0;
    const float aspect=16.f/9;
    const float native=40*aspect/1.25f;
    const auto stock=fov::projection(native,40,40,aspect,40,true);
    CHECK(stock.degrees==native && stock.scale==1);
    const auto view=fov::projection(native,40,40,aspect,60,true);
    CHECK(std::abs(view.degrees-85.33333f)<.001f);
    CHECK(std::abs(28*view.scale-16.4562f)<.001f);
    CHECK(fov::projection(native,40,40,aspect,60,false).scale==1);
    CHECK(fov::projection(native,40,40,aspect,0,true).degrees==native);
    CHECK(fov::projection(native,45,40,aspect,60,true).degrees==native);
    CHECK(fov::projection(native,40,40,4,60,true).scale==1);
    fov::Zoom zoom{28,15,50};
    CHECK(!defaults.usesShoulder() && defaults.shoulderOffset==2 && defaults.shoulderTransition==.65f);
    defaults.shoulderEnabled=true;
    CHECK(defaults.usesShoulder());
    CHECK(defaults.active() && !defaults.needsRenderer());
    defaults.shoulderEnabled=false;
    CHECK(!defaults.active() && defaults.shoulderOffset==2);
    fov::ShoulderTransition slide;
    CHECK(slide.advance({15,15,50},defaults.shoulderOffset,defaults.shoulderThreshold,
                        defaults.shoulderTransition,.325f)==1);
    slide={};
    defaults.shoulderTransition=.5f;
    auto step=[&](float target,float dt) {
        return slide.advance({target,15,50},1.5f,defaults.shoulderThreshold,defaults.shoulderTransition,dt);
    };
    CHECK(step(20.26f,1)==0);
    CHECK(step(20.25f,.125f)==.234375f);
    CHECK(step(20,.125f)==.75f);
    CHECK(step(28,0)==.75f);
    CHECK(step(28,.125f)==.234375f);
    CHECK(step(28,.125f)==0);
    CHECK(step(20,.5f)==1.5f && step(20,1)==1.5f);
    CHECK(step(21,.5f)==0);
    CHECK(slide.advance(zoom,-1.5f,.5f,0,0)==-1.5f);
    CHECK(slide.advance(zoom,-1.5f,.15f,0,0)==0);
    CHECK(slide.advance({15,15,15},1.5f,.15f,.5f,1)==0);
    for (int i=0;i<30;++i) step(15,1.f/60);
    CHECK(std::abs(step(15,0)-1.5f)<.0001f);
    CHECK(slide.advance(zoom,0,.15f,.5f,0)==0 && slide.phase==0);
    using P=fov::Point;
    fov::ShoulderFrame frame;
    P anchor{10,1,20}, previous{9,1,18}, focus{};
    for (float offset : {2.f,-2.f,1.f,0.f}) {
        frame.begin(anchor,previous,{3,0,4},offset);
        CHECK(std::abs(anchor.x-(10+.6f*offset))<.00001f);
        CHECK(std::abs(anchor.z-(20+.8f*offset))<.00001f);
        CHECK(std::abs((anchor.x-previous.x)-1)<.00001f);
        CHECK(std::abs((anchor.z-previous.z)-2)<.00001f);
        // Mirror the gameplay update's focus and end-of-frame history copies.
        focus=previous=anchor;
        focus.y+=3;
        frame.finish(anchor,previous,focus);
        CHECK(anchor.x==10 && anchor.z==20 && previous.x==10 && previous.z==20);
        CHECK(focus.x==10 && focus.y==4 && focus.z==20);
        previous={9,1,18};
    }
    frame.begin(anchor,previous,{0,1,0},2);
    CHECK(!frame.shifted && previous.x==9);
    previous=anchor;
    frame.begin(anchor,previous,{0,0,-1},2);
    CHECK(anchor.z==18 && previous.z==18);
    frame.finish(anchor,previous,focus);
    CHECK(previous.z==20);
    float smooth=28;
    for (int i=0;i<1000;++i) fov::compensated(zoom,smooth,view.scale,[]{});
    CHECK(zoom.target==28 && smooth==28);
    fov::compensated(zoom,smooth,view.scale,[&] {
        zoom.target=zoom.minimum;
        smooth=zoom.maximum;
    });
    CHECK(std::abs(zoom.target-15)<.001f && std::abs(smooth-50)<.001f);
    CHECK(zoom.minimum==15 && zoom.maximum==50);
    return 0;
}

int wmain(int argc,wchar_t** argv) {
    using namespace lu;
    if (argc==4) {
        CHECK(sceneFeatures(argv[1],argv[2]).needsCompanion()==(_wtoi(argv[3])==1));
        return 0;
    }
    CHECK(argc==1);
    if (testGameplayCamera()) return 1;
    Settings defaults;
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
    defaults.lighting.ssr.environment=true;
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
    tap('E');
    CHECK(controls.lighting.ssr.environment && controls.forScene(true).effects.ssr.environment);
    tap('L');
    CHECK(controls.view.mode==RenderView::normal && !controls.showEmission);
    CHECK(controls.lighting.ssr.enabled && controls.lighting.lights.enabled);
    CHECK(tap(VK_F12)==TraceAction::none);
    CHECK(controls.lodDistance(defaults)==400);
    CHECK(tap('0')==TraceAction::stop && controls.vanilla);
    CHECK(controls.lodDistance(defaults)==100);
    CHECK(!controls.probesActive());
    tap('0');
    CHECK(!controls.vanilla && controls.lodDistance(defaults)==400);
    CHECK(controls.probesActive());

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
    tap('E');
    CHECK(!controls.lighting.ssr.environment && controls.lighting.ssr.enabled);
    CHECK(!controls.probesActive());
    shift=true;
    tap('E');
    const auto isolated=controls.forScene(false);
    CHECK(controls.probesActive());
    CHECK(isolated.view.mode==RenderView::environment && isolated.effects.ssr.environment);
    CHECK(!isolated.effects.ssr.enabled && !isolated.effects.lights.enabled && !isolated.effects.shadows.enabled);
    CHECK(controls.forScene(true).effects.ssr.environment && controls.forScene(true).view.mode==RenderView::environment);
    tap('E');
    shift=false;
    CHECK(controls.view.mode==RenderView::normal && !controls.lighting.ssr.environment);
    tap('E');
    CHECK(controls.forScene(false).effects.ssr.environment);
    for (unsigned i=1;i<=6;++i) {
        tap('T');
        CHECK(controls.view.mode==RenderView::ssr && controls.view.index==i);
        CHECK(!controls.forScene(false).effects.ssr.environment);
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
