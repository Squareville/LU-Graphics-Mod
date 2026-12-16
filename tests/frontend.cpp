// Simulate a UI transition without the game or Lucurate.
static int frontend=1;
extern "C" __declspec(dllexport) int __cdecl LotFrontendActive() { return frontend; }
extern "C" __declspec(dllexport) void __cdecl SetFrontend(int value) { frontend=value; }

#include "../tools/LUGraphics/bindings.h"
extern "C" __declspec(dllexport) int __cdecl VisitLotTransforms(void* context,lot::TransformReport report,lot::Stats*) {
    lot::Transform tr{{{1,0,0},{0,1,0},{0,0,1}},{-.04f,-2.25f,-.97f},1};
    report(context,1,7393,"SceneNode",true,tr);
    return 0;
}
