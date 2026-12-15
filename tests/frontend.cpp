// Simulate a UI transition without the game or Lucurate.
static int frontend=1;
extern "C" __declspec(dllexport) int __cdecl LotFrontendActive() { return frontend; }
extern "C" __declspec(dllexport) void __cdecl SetFrontend(int value) { frontend=value; }
