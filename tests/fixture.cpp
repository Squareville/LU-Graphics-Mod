#include "msaa.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using lu::Com;

namespace {
void check(HRESULT status, const char* operation) {
    if (FAILED(status)) { std::fprintf(stderr, "%s: %08lX\n", operation, static_cast<unsigned long>(status)); std::exit(1); }
}
void require(bool value, const char* operation) {
    if (!value) { std::fprintf(stderr, "%s\n", operation); std::exit(1); }
}

void frame(IDirect3DDevice9* device, unsigned samples, unsigned generation, unsigned index) {
    auto* api = device->lpVtbl;
    IDirect3DSurface9 *back = nullptr, *depth = nullptr;
    check(api->GetRenderTarget(device, 0, &back), "backbuffer");
    check(api->GetDepthStencilSurface(device, &depth), "depth");
    const Com<IDirect3DSurface9> back_ref(back), depth_ref(depth);
    D3DSURFACE_DESC desc{};
    check(back->lpVtbl->GetDesc(back, &desc), "backbuffer description");

    IDirect3DTexture9* ui_texture = nullptr;
    check(api->CreateTexture(device, 64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
        D3DPOOL_DEFAULT, &ui_texture, nullptr), "UI texture");
    const Com<IDirect3DTexture9> ui_ref(ui_texture);
    IDirect3DSurface9* ui = nullptr;
    check(ui_texture->lpVtbl->GetSurfaceLevel(ui_texture, 0, &ui), "UI surface");
    const Com<IDirect3DSurface9> ui_surface(ui);
    check(api->SetDepthStencilSurface(device, nullptr), "detach depth");
    check(api->SetRenderTarget(device, 0, ui), "offscreen UI");
    check(api->Clear(device, 0, nullptr, D3DCLEAR_TARGET, 0xff008800, 1, 0), "UI clear");
    check(api->SetRenderTarget(device, 0, back), "scene target");
    check(api->SetDepthStencilSurface(device, depth), "scene depth");
    const D3DVIEWPORT9 viewport{0, 0, desc.Width, desc.Height, 0, 1};
    check(api->SetViewport(device, &viewport), "viewport");
    check(api->Clear(device, 0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
        0xff000000, 1, 0), "scene clear");
    {
        IDirect3DSurface9 *color = nullptr, *z = nullptr;
        check(api->GetRenderTarget(device, 0, &color), "active color");
        check(api->GetDepthStencilSurface(device, &z), "active depth");
        const Com<IDirect3DSurface9> color_ref(color), z_ref(z);
        D3DSURFACE_DESC c{}, d{};
        check(color->lpVtbl->GetDesc(color, &c), "MSAA color description");
        check(z->lpVtbl->GetDesc(z, &d), "MSAA depth description");
        require(static_cast<unsigned>(c.MultiSampleType) == samples && static_cast<unsigned>(d.MultiSampleType) == samples &&
            c.MultiSampleQuality == d.MultiSampleQuality, "unmatched MSAA surfaces");
        // A no-op rebind must not end the scene's private depth lifetime.
        check(api->SetRenderTarget(device, 0, color), "same-target rebind");
        check(api->SetDepthStencilSurface(device, z), "same-depth rebind");
    }
    check(api->BeginScene(device), "BeginScene");
    check(api->SetVertexShader(device, nullptr), "fixed vertex shader");
    check(api->SetPixelShader(device, nullptr), "fixed pixel shader");
    check(api->SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE), "FVF");
    const struct { D3DRENDERSTATETYPE state; DWORD value; } settings[] = {
        {D3DRS_ZENABLE, D3DZB_TRUE}, {D3DRS_ZWRITEENABLE, TRUE}, {D3DRS_LIGHTING, FALSE},
        {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_ALPHABLENDENABLE, FALSE},
        {D3DRS_MULTISAMPLEMASK, MAXDWORD}, {D3DRS_MULTISAMPLEANTIALIAS, FALSE}
    };
    for (const auto& setting : settings) check(api->SetRenderState(device, setting.state, setting.value), "render state");
    check(api->SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1), "color operation");
    check(api->SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE), "diffuse color");
    IDirect3DStateBlock9* state = nullptr;
    check(api->CreateStateBlock(device, D3DSBT_ALL, &state), "state block");
    const Com<IDirect3DStateBlock9> state_ref(state);
    check(api->SetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, TRUE), "temporary AA state");
    check(state->lpVtbl->Apply(state), "disable AA through state block");
    const struct Vertex { float x, y, z, rhw; DWORD color; } white[] = {
        {34.375f, 23.25f, .25f, 1, 0xffffffff}, {desc.Width-31.25f, desc.Height-29.125f, .25f, 1, 0xffffffff},
        {34.375f, desc.Height-29.125f, .25f, 1, 0xffffffff}
    };
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "white triangle");
    Vertex red[3];
    for (unsigned i = 0; i < 3; ++i) { red[i] = white[i]; red[i].z = .75f; red[i].color = 0xffff0000; }
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, red, sizeof(Vertex)), "occluded triangle");
    {
        IDirect3DVertexBuffer9* vertices = nullptr;
        IDirect3DIndexBuffer9* indices = nullptr;
        check(api->CreateVertexBuffer(device, sizeof(red), 0, 0, D3DPOOL_DEFAULT, &vertices, nullptr), "vertices");
        check(api->CreateIndexBuffer(device, 3 * sizeof(WORD), 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &indices, nullptr), "indices");
        const Com<IDirect3DVertexBuffer9> vertex_ref(vertices);
        const Com<IDirect3DIndexBuffer9> index_ref(indices);
        void* bytes = nullptr;
        check(vertices->lpVtbl->Lock(vertices, 0, 0, &bytes, 0), "vertex lock");
        std::memcpy(bytes, red, sizeof(red));
        check(vertices->lpVtbl->Unlock(vertices), "vertex unlock");
        const WORD order[] = {0, 1, 2};
        check(indices->lpVtbl->Lock(indices, 0, 0, &bytes, 0), "index lock");
        std::memcpy(bytes, order, sizeof(order));
        check(indices->lpVtbl->Unlock(indices), "index unlock");
        check(api->SetStreamSource(device, 0, vertices, 0, sizeof(Vertex)), "vertex binding");
        check(api->SetIndices(device, indices), "index binding");
        check(api->DrawPrimitive(device, D3DPT_TRIANGLELIST, 0, 1), "vertex-buffer draw");
        check(api->DrawIndexedPrimitive(device, D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1), "indexed draw");
        check(api->DrawIndexedPrimitiveUP(device, D3DPT_TRIANGLELIST, 0, 3, 1, order, D3DFMT_INDEX16,
            red, sizeof(Vertex)), "indexed UP draw");
        check(api->SetStreamSource(device, 0, nullptr, 0, 0), "vertex detach");
        check(api->SetIndices(device, nullptr), "index detach");
    }
    DWORD client_aa = TRUE;
    check(api->GetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, &client_aa), "client AA state");
    require(client_aa == FALSE, "the client's AA state was not restored");
    check(api->EndScene(device), "EndScene");

    IDirect3DSurface9* readback = nullptr;
    check(api->CreateOffscreenPlainSurface(device, desc.Width, desc.Height, desc.Format,
        D3DPOOL_SYSTEMMEM, &readback, nullptr), "readback surface");
    const Com<IDirect3DSurface9> readback_ref(readback);
    check(api->GetRenderTargetData(device, back, readback), "readback");
    D3DLOCKED_RECT lock{};
    check(readback->lpVtbl->LockRect(readback, &lock, nullptr, D3DLOCK_READONLY), "readback lock");
    unsigned fractional = 0, red_pixels = 0, white_pixels = 0;
    for (UINT y = 0; y < desc.Height; ++y) {
        const auto* row = reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits) + y * lock.Pitch);
        for (UINT x = 0; x < desc.Width; ++x) {
            const auto pixel = row[x] & 0x00ffffff;
            const auto r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
            if (r == g && g == b && r > 0 && r < 255) ++fractional;
            if (r > g) ++red_pixels;
            if (pixel == 0x00ffffff) ++white_pixels;
        }
    }
    check(readback->lpVtbl->UnlockRect(readback), "readback unlock");
    require(red_pixels == 0 && white_pixels > 1000, "depth/color corruption");
    require(samples ? fractional > 100 : fractional == 0, "fractional coverage mismatch");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "Present");
    std::printf("frame,%u,%u,%u,%u,%u,%u,%u\n", generation, index, samples, desc.Width, desc.Height, fractional, white_pixels);
}

void negative_controls(IDirect3DDevice9* device) {
    auto* api = device->lpVtbl;
    IDirect3DSurface9 *back = nullptr, *depth = nullptr;
    check(api->GetRenderTarget(device, 0, &back), "negative backbuffer");
    check(api->GetDepthStencilSurface(device, &depth), "negative depth");
    const Com<IDirect3DSurface9> back_ref(back), depth_ref(depth);
    const D3DRECT partial{0, 0, 100, 100};
    const auto flags = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    check(api->Clear(device, 1, &partial, flags, 0, 1, 0), "partial clear");
    IDirect3DSurface9* unchanged = nullptr;
    check(api->GetRenderTarget(device, 0, &unchanged), "partial-clear target");
    require(unchanged == back, "partial clear incorrectly enabled MSAA");
    unchanged->lpVtbl->Release(unchanged);
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "partial-clear Present");

    check(api->Clear(device, 0, nullptr, flags, 0, 1, 0), "interrupted scene clear");
    // Rebinding the original single-sample depth interrupts AA; subsequent geometry uses the original target.
    check(api->SetDepthStencilSurface(device, depth), "interrupted depth handoff");
    check(api->BeginScene(device), "negative BeginScene");
    const struct Vertex { float x, y, z, rhw; DWORD color; } white[] = {
        {10, 10, .25f, 1, 0xffffffff}, {100, 100, .25f, 1, 0xffffffff}, {10, 100, .25f, 1, 0xffffffff}
    };
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "late geometry");
    check(api->EndScene(device), "negative EndScene");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "interrupted Present");

    check(api->Clear(device, 0, nullptr, flags, 0, 1, 0), "sample-mask scene clear");
    check(api->BeginScene(device), "sample-mask BeginScene");
    check(api->SetRenderState(device, D3DRS_MULTISAMPLEMASK, 1), "sample-mask control");
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "masked geometry");
    DWORD mask = 0;
    check(api->GetRenderState(device, D3DRS_MULTISAMPLEMASK, &mask), "sample-mask query");
    require(mask == 1, "intentional sample mask was overwritten");
    check(api->EndScene(device), "sample-mask EndScene");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "sample-mask Present");
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    require(argc == 3, "usage: fixture adapter.dll samples");
    const auto module = LoadLibraryW(argv[1]);
    require(module != nullptr, "adapter load failed");
    const auto create = reinterpret_cast<IDirect3D9* (WINAPI*)(UINT)>(GetProcAddress(module, "Direct3DCreate9"));
    require(create != nullptr, "Direct3DCreate9 export missing");
    const Com<IDirect3D9> factory(create(D3D_SDK_VERSION));
    require(bool(factory), "Direct3DCreate9 failed");
    const auto window = CreateWindowExW(0, L"STATIC", L"LU MSAA fixture", WS_OVERLAPPEDWINDOW,
        0, 0, 960, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "hidden fixture window failed");
    D3DPRESENT_PARAMETERS p{};
    p.BackBufferWidth = 640; p.BackBufferHeight = 360; p.BackBufferFormat = D3DFMT_X8R8G8B8;
    p.BackBufferCount = 1; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.hDeviceWindow = window;
    p.Windowed = TRUE; p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_D24S8;
    p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    check(factory->lpVtbl->CreateDevice(factory.get(), D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &device), "CreateDevice");
    const Com<IDirect3DDevice9> device_ref(device);
    const auto samples = static_cast<unsigned>(_wtoi(argv[2]));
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
        for (unsigned i = 0; i < 5; ++i) frame(device, samples, generation, i);
    }
    if (samples) negative_controls(device);
    DestroyWindow(window);
    return 0;
}
