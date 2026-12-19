#include "fixture.h"

namespace fixture {
// Simulate a depth-tested translucent layer across the center and AO contact.
void blendLayer(IDirect3DDevice9* d,UINT width,UINT height,DWORD rgba,bool additive,
                IDirect3DPixelShader9* sky) {
    auto a=d->lpVtbl;
    IDirect3DStateBlock9* saved;
    check(a->CreateStateBlock(d,D3DSBT_ALL,&saved),"save particle state");
    Com<IDirect3DStateBlock9> hold(saved);
    check(a->SetVertexShader(d,nullptr),"particle VS");
    check(a->SetPixelShader(d,sky),"particle PS");
    check(a->SetFVF(d,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1),"particle layout");
    for (auto [key,value]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,0u},
        {D3DRS_ALPHATESTENABLE,0u},{D3DRS_ALPHABLENDENABLE,1u},{D3DRS_LIGHTING,0u},
        {D3DRS_SRCBLEND,UINT(additive?D3DBLEND_ONE:D3DBLEND_SRCALPHA)},
        {D3DRS_DESTBLEND,UINT(additive?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA)}})
        check(a->SetRenderState(d,key,value),"particle state");
    for (auto key:{D3DTSS_COLOROP,D3DTSS_ALPHAOP})
        check(a->SetTextureStageState(d,0,key,D3DTOP_SELECTARG1),"particle op");
    for (auto key:{D3DTSS_COLORARG1,D3DTSS_ALPHAARG1})
        check(a->SetTextureStageState(d,0,key,D3DTA_DIFFUSE),"particle color");
    float x=width*.47f,y=height*.46f,r=width*.62f,b=height*.54f;
    const struct {float x,y,z,w; DWORD color;float u,v;} q[]={
        {x,y,0,1,rgba,0,0},{r,y,0,1,rgba,1,0},{x,b,0,1,rgba,0,1},{r,b,0,1,rgba,1,1}};
    check(a->DrawPrimitiveUP(d,D3DPT_TRIANGLESTRIP,2,q,sizeof q[0]),"particle");
    check(saved->lpVtbl->Apply(saved),"restore particle state");
}
} // namespace fixture

using namespace fixture;
int wmain(int argc, wchar_t** argv) {
    const bool bokeh=argc==5 && !wcscmp(argv[2],L"bokeh");
    require(bokeh || argc == 3 || argc >= 6, "usage: fixture adapter.dll samples");
    void (__cdecl* lightScene)(int)=nullptr;
    if (argc==10 && _wtoi(argv[8])>=17) {
        auto provider=LoadLibraryW(argv[9]);
        require(provider!=nullptr,"light mock");
        auto fn=GetProcAddress(provider,"SetFrontend");
        require(fn!=nullptr,"light scene switch");
        memcpy(&lightScene,&fn,sizeof lightScene);
    }
    const auto module = LoadLibraryW(argv[1]);
    require(module != nullptr, "adapter load failed");
    const auto create = reinterpret_cast<IDirect3D9* (WINAPI*)(UINT)>(GetProcAddress(module, "Direct3DCreate9"));
    require(create != nullptr, "Direct3DCreate9 export missing");
    const Com<IDirect3D9> factory(create(D3D_SDK_VERSION));
    require(bool(factory), "Direct3DCreate9 failed");
    if (argc==3 && !wcscmp(argv[2],L"native")) {
        MEMORY_BASIC_INFORMATION info{};
        require(VirtualQuery(factory->lpVtbl,&info,sizeof info) && info.AllocationBase!=module,
                "disabled configuration wrapped the native factory");
        return 0;
    }
    const auto window = CreateWindowExW(0, L"STATIC", L"LU MSAA fixture", WS_OVERLAPPEDWINDOW,
        0, 0, 960, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "hidden fixture window failed");
    D3DPRESENT_PARAMETERS p{};
    p.BackBufferWidth = 640; p.BackBufferHeight = 360; p.BackBufferFormat = D3DFMT_X8R8G8B8;
    const int bench = argc == 10 ? (!wcscmp(argv[9], L"--plastic") ? 3 : !wcscmp(argv[9], L"--dense") ? 2 : !wcscmp(argv[9], L"--bench")) : 0;
    bool frontendTest=argc==14 && !wcscmp(argv[9],L"--shadows") && argv[13][0]!=L'-';
    if (frontendTest) {
        auto mock=LoadLibraryW(argv[13]);
        require(mock && GetProcAddress(mock,"SetFrontend"),"load scene provider");
    }
    bool denseShadows=argc==14 && !wcscmp(argv[13],L"--dense");
    bool timeShadows=denseShadows || (argc==14 && !wcscmp(argv[13],L"--bench"));
    if (bench || timeShadows) { p.BackBufferWidth = 3840; p.BackBufferHeight = 2160; }
    p.BackBufferCount = 1; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.hDeviceWindow = window;
    p.Windowed = TRUE; p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_D24S8;
    p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    check(factory->lpVtbl->CreateDevice(factory.get(), D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &device), "CreateDevice");
    const Com<IDirect3DDevice9> device_ref(device);
    if (bokeh) { bokehTest(device,argv[3],_wtoi(argv[4])); return 0; }
    if (argc==3 && !wcscmp(argv[2],L"reconstruct")) { reconstructionTest(device); return 0; }
    if (argc==3 && !wcscmp(argv[2],L"spatial")) { spatialTest(device); return 0; }
    if (argc==3 && !wcsncmp(argv[2],L"camera",6)) {
        cameraTest(device,argv[2],1);
        p.BackBufferWidth*=2;
        p.BackBufferHeight*=2;
        check(device->lpVtbl->Reset(device,&p),"camera reset");
        cameraTest(device,argv[2],2);
        return 0;
    }
    if (argc==3 && !wcscmp(argv[2],L"trace")) { traceTest(device); return 0; }
    const auto samples = static_cast<unsigned>(_wtoi(argv[2]));
    if (argc==13 && !wcscmp(argv[9],L"--toggle")) {
        auto keys=reinterpret_cast<void(*)(bool,bool,int)>(GetProcAddress(module,"SetTestKeys"));
        require(keys!=nullptr,"mock keyboard");
        auto step=[&](bool active,bool ctrl,int key) {
            keys(active,ctrl,key);
            check(device->lpVtbl->Present(device,nullptr,nullptr,nullptr,nullptr),"toggle present");
        };
        auto verify=[&](bool vanilla) {
            // Read actual raster coverage and the stock circle on the same device.
            frame(device,vanilla ? 0 : samples,0,0);
            shadow_test(device,argv[3],argv[11],argv[12],vanilla ? 24 : 23,false,samples,false);
        };
        // With no Hotkeys setting, Ctrl+F6 must leave shadows enabled.
        step(true,true,VK_F6);
        verify(false);
        step(false,true,'0');
        verify(false);
        step(true,false,'0');
        verify(false);
        step(true,false,0);
        step(true,true,'0');
        verify(true); // holding across several presents must not toggle back
        step(true,false,0);
        check(device->lpVtbl->Reset(device,&p),"reset during vanilla");
        verify(true);
        step(true,true,'0');
        verify(false);
        return 0;
    }
    const bool debug = argc >= 6 && _wtoi(argv[5]) != 0;
    for (unsigned generation = 0; generation < 3; ++generation) {
        if (generation) {
            if (generation == 1) {
                IDirect3DSurface9* held = nullptr;
                check(device->lpVtbl->GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &held), "held backbuffer");
                const auto blocked = device->lpVtbl->Reset(device, &p);
                held->lpVtbl->Release(held);
                require(blocked == D3DERR_INVALIDCALL, "expected failed Reset with outstanding client reference");
            }
            p.BackBufferWidth = generation == 1 ? 896 : 640;
            p.BackBufferHeight = generation == 1 ? 512 : 360;
            check(device->lpVtbl->Reset(device, &p), "Reset");
        }
        if ((argc==13 || frontendTest || timeShadows) && !wcscmp(argv[9],L"--shadows")) {
            shadow_test(device,argv[3],argv[11],argv[12],_wtoi(argv[10]),timeShadows,_wtoi(argv[2]),denseShadows);
            if(timeShadows) return 0;
            continue;
        }
        // Exercise character select -> gameplay -> character select with the same attached item.
        if (lightScene) lightScene((_wtoi(argv[8])==34 || _wtoi(argv[8])==35) && generation!=1);
        if (argc >= 6) materialTest(device, argv[3], _wtoi(argv[4]) != 0, debug, argc >= 7 ? argv[6] : nullptr, argc >= 8 && _wtoi(argv[7]) != 0, argc >= 9 ? _wtoi(argv[8]) : 0, bench, generation==1);
        if (bench) return 0;
        if (debug) continue;
        for (unsigned i = 0; i < 5; ++i) frame(device, samples, generation, i);
    }
    if (samples && !debug) negative_controls(device);
    DestroyWindow(window);
    return 0;
}
