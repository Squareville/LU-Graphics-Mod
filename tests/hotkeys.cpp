#include "hotkeys.h"
#include "keyboard.h"
#include <cstdio>

static bool focused=true, ctrl=true;
static int key;
bool lu::gameFocused() { return focused; }
bool lu::keyDown(int code) { return code==VK_CONTROL ? ctrl : code==key; }

#define CHECK(expr) do { if (!(expr)) { std::puts(#expr); return 1; } } while (0)
int main() {
    using namespace lu;
    Settings defaults;
    CHECK(!defaults.active());
    defaults.debug.view=AoView::casters;
    CHECK(defaults.active() && defaults.needsReplay());
    Controls inspector(defaults);
    defaults.debug.view=AoView::normal;
    CHECK(inspector.aoView==AoView::casters);
    defaults.samples=D3DMULTISAMPLE_2_SAMPLES;
    CHECK(defaults.active() && !defaults.needsReplay());
    defaults.shadows.ssr.enabled=defaults.shadows.lights.enabled=true;
    defaults.bloom=defaults.gtao=true;
    Controls controls(defaults);
    auto frame=[&](int k) { key=k; return controls.update(defaults); };
    auto tap=[&](int k) { frame(0); return frame(k); };

    focused=false;
    tap('R');
    CHECK(controls.shadows.ssr.enabled);
    focused=true;
    ctrl=false;
    tap('R');
    ctrl=true;
    frame('R');
    CHECK(controls.shadows.ssr.enabled);
    tap('R');
    frame('R');
    CHECK(!controls.shadows.ssr.enabled && defaults.shadows.ssr.enabled);
    tap('R');
    CHECK(controls.shadows.ssr.enabled);
    for (int i=1;i<=6;++i) {
        tap('T');
        CHECK(controls.aoView==AoView::reflection && controls.shadows.ssr.debug==i);
    }
    tap('T');
    CHECK(controls.aoView==AoView::normal);
    for (unsigned i=1;i<=5;++i) {
        tap('Y');
        CHECK(controls.aoView==AoView::lights && controls.shadows.lights.debug==i);
    }
    tap('Y');
    CHECK(controls.aoView==AoView::normal);
    tap(VK_F9);
    CHECK(controls.showEmission);
    tap(VK_F10);
    CHECK(!controls.showEmission && controls.aoView==AoView::isolated);
    CHECK(tap(VK_F12)==TraceAction::start);
    CHECK(frame(VK_F12)==TraceAction::none);
    CHECK(tap('0')==TraceAction::stop && controls.vanilla);
    CHECK(tap(VK_F12)==TraceAction::none);
    defaults.debug.hotkeys=false;
    tap('0');
    CHECK(!controls.vanilla);
    tap('R');
    CHECK(controls.shadows.ssr.enabled && tap(VK_F12)==TraceAction::none);
    bool previous=false;
    key='P';
    CHECK(!inspectorPressed(false,previous));
    CHECK(inspectorPressed(true,previous));
    CHECK(!inspectorPressed(true,previous));
}
