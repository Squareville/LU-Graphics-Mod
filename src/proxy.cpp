#include "bloom.h"
#include <atomic>
#include <string>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
D3DMULTISAMPLE_TYPE ReadSettings(bool& bloom, bool& debug, bool& gtao, int& aoDebug) {
    wchar_t path[MAX_PATH]{}, value[16]{};
    const auto size = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, MAX_PATH);
    if (!size || size >= MAX_PATH) return D3DMULTISAMPLE_NONE;
    auto* file = wcsrchr(path, L'\\');
    if (!file || wcscpy_s(file + 1, MAX_PATH - (file + 1 - path), L"LU-Graphics.ini"))
        return D3DMULTISAMPLE_NONE;
    GetPrivateProfileStringW(L"Bloom", L"Enabled", L"1", value, 16, path);
    bloom = !wcscmp(value, L"1");
    GetPrivateProfileStringW(L"Bloom", L"Debug", L"0", value, 16, path);
    debug = bloom && !wcscmp(value, L"1");
    GetPrivateProfileStringW(L"GTAO", L"Enabled", L"0", value, 16, path);
    gtao = !wcscmp(value, L"1");
    GetPrivateProfileStringW(L"GTAO", L"Debug", L"0", value, 16, path);
    aoDebug = !gtao ? 0 : !wcscmp(value, L"1") ? 1 : !wcscmp(value, L"2") ? 2 : 0;
    GetPrivateProfileStringW(L"MSAA", L"Samples", L"4", value, 16, path);
    if (!wcscmp(value, L"4")) return D3DMULTISAMPLE_4_SAMPLES;
    if (!wcscmp(value, L"2")) return D3DMULTISAMPLE_2_SAMPLES;
    return D3DMULTISAMPLE_NONE;
}

HMODULE SystemD3D9() {
    static const auto module = []() -> HMODULE {
        wchar_t path[MAX_PATH]{};
        const auto length = GetSystemDirectoryW(path, MAX_PATH);
        if (!length || length >= MAX_PATH) return nullptr;
        const auto dll_path = std::wstring(path, length) + L"\\d3d9.dll";
        return LoadLibraryExW(dll_path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return module;
}

struct FactoryProxy {
    IDirect3D9 iface;
    IDirect3D9* native;
    D3DMULTISAMPLE_TYPE samples;
    bool bloom, debug, gtao;
    int aoDebug;
    std::atomic<ULONG> references{1};
};

struct DeviceProxy {
    IDirect3DDevice9 iface;
    IDirect3DDevice9* native;
    FactoryProxy* factory;
    lu::Msaa msaa{};
    bool available = true;
    bool showEmission = factory->debug && !factory->aoDebug;
    lu::AoView aoView = factory->aoDebug == 2 ? lu::AoView::fresnel : factory->aoDebug ? lu::AoView::isolated : lu::AoView::normal;
    bool f8 = false, f9 = false, f10 = false, f11 = false;
    lu::Bloom* bloom = nullptr;
    ~DeviceProxy() { lu::destroy_bloom(bloom); }
    std::atomic<ULONG> references{1};
};

static_assert(std::is_standard_layout_v<FactoryProxy> && std::is_standard_layout_v<DeviceProxy>);

template<class Proxy, class Interface>
Proxy* ProxyOf(Interface* iface) {
    return reinterpret_cast<Proxy*>(iface);
}

template<class Proxy, class Interface>
ULONG STDMETHODCALLTYPE AddRef(Interface* iface) {
    auto* proxy = ProxyOf<Proxy>(iface);
    proxy->native->lpVtbl->AddRef(proxy->native);
    return ++proxy->references;
}

ULONG STDMETHODCALLTYPE FactoryRelease(IDirect3D9* iface) {
    auto* proxy = ProxyOf<FactoryProxy>(iface);
    proxy->native->lpVtbl->Release(proxy->native);
    const ULONG remaining = --proxy->references;
    if (!remaining) delete proxy;
    return remaining;
}

ULONG STDMETHODCALLTYPE DeviceRelease(IDirect3DDevice9* iface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    proxy->native->lpVtbl->Release(proxy->native);
    const ULONG remaining = --proxy->references;
    if (!remaining) {
        FactoryRelease(&proxy->factory->iface);
        delete proxy;
    }
    return remaining;
}

template<class Proxy, class Interface>
HRESULT QueryInterface(Interface* iface, REFIID iid, void** result, REFIID own_iid) {
    if (!result) return E_POINTER;
    if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, own_iid)) {
        *result = iface;
        AddRef<Proxy>(iface);
        return S_OK;
    }
    auto* native = ProxyOf<Proxy>(iface)->native;
    const HRESULT status = native->lpVtbl->QueryInterface(native, iid, result);
    return status;
}

HRESULT STDMETHODCALLTYPE FactoryQueryInterface(IDirect3D9* iface, REFIID iid, void** result) {
    return QueryInterface<FactoryProxy>(iface, iid, result, IID_IDirect3D9);
}

HRESULT STDMETHODCALLTYPE DeviceQueryInterface(IDirect3DDevice9* iface, REFIID iid, void** result) {
    return QueryInterface<DeviceProxy>(iface, iid, result, IID_IDirect3DDevice9);
}

template<class Proxy, auto Slot, class Method>
struct Forward;

template<class Proxy, auto Slot, class Result, class Interface, class... Args>
struct Forward<Proxy, Slot, Result (STDMETHODCALLTYPE*)(Interface*, Args...)> {
    static Result STDMETHODCALLTYPE Call(Interface* iface, Args... args) {
        auto* native = ProxyOf<Proxy>(iface)->native;
        return (native->lpVtbl->*Slot)(native, args...);
    }
};

HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3DDevice9* iface, IDirect3D9** result) {
    if (!result) return D3DERR_INVALIDCALL;
    *result = &ProxyOf<DeviceProxy>(iface)->factory->iface;
    AddRef<FactoryProxy>(*result);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE Present(IDirect3DDevice9* iface, const RECT* src, const RECT* dst,
                                  HWND window, const RGNDATA* dirty) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->factory->debug || proxy->factory->aoDebug) {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        auto pressed = [&](int key, bool& previous) {
            const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(key) & 0x8000);
            const bool trigger = down && !previous && (GetAsyncKeyState(VK_CONTROL) & 0x8000);
            previous = down;
            return trigger;
        };
        using lu::AoView;
        if (proxy->factory->aoDebug && pressed(VK_F8,proxy->f8)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::applied ? AoView::coverage :
                            proxy->aoView == AoView::coverage ? AoView::fresnel :
                            proxy->aoView == AoView::fresnel ? AoView::normal : AoView::applied;
        }
        if (proxy->factory->debug && pressed(VK_F9,proxy->f9)) {
            proxy->showEmission = !proxy->showEmission;
            proxy->aoView = AoView::normal;
        }
        if (proxy->factory->aoDebug && pressed(VK_F10,proxy->f10)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::isolated ? AoView::normal : AoView::isolated;
        }
        if (proxy->factory->aoDebug && pressed(VK_F11,proxy->f11)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::bypass ? AoView::normal : AoView::bypass;
        }
    }
    lu::present_bloom(proxy->bloom);
    proxy->msaa.finish(native);
    return native->lpVtbl->Present(native, src, dst, window, dirty);
}

HRESULT STDMETHODCALLTYPE Reset(IDirect3DDevice9* iface, D3DPRESENT_PARAMETERS* parameters) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    proxy->msaa.finish(native, false);
    proxy->msaa = {};
    lu::destroy_bloom(proxy->bloom);
    proxy->bloom = nullptr;
    const auto status = native->lpVtbl->Reset(native, parameters);
    proxy->available = SUCCEEDED(status);
    return status;
}

HRESULT STDMETHODCALLTYPE Clear(IDirect3DDevice9* iface, DWORD count, const D3DRECT* rects, DWORD flags,
                               D3DCOLOR color, float z, DWORD stencil) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::before_clear(proxy->bloom, native, flags);
    const auto status = native->lpVtbl->Clear(native, count, rects, flags, color, z, stencil);
    if (SUCCEEDED(status) && proxy->available) {
        if (proxy->factory->samples != D3DMULTISAMPLE_NONE)
            proxy->msaa.clear(native, proxy->factory->samples, count, rects, flags, color, z, stencil);
        if (proxy->factory->bloom || proxy->factory->gtao) {
            if (!proxy->bloom) proxy->bloom = lu::create_bloom(proxy->factory->bloom, proxy->factory->gtao);
            lu::begin_bloom(proxy->bloom, native, proxy->msaa, count, rects, flags, z, stencil, proxy->showEmission, proxy->aoView);
        }
    }
    return status;
}

HRESULT STDMETHODCALLTYPE EndScene(IDirect3DDevice9* iface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    lu::finish_bloom(proxy->bloom, native);
    const auto status = native->lpVtbl->EndScene(native);
    if (SUCCEEDED(status)) proxy->msaa.finish(native);
    return status;
}

HRESULT STDMETHODCALLTYPE SetRenderTarget(IDirect3DDevice9* iface, DWORD slot, IDirect3DSurface9* surface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    auto& aa = proxy->msaa;
    if (proxy->bloom) lu::change_target(proxy->bloom, native, slot, surface);
    if (aa.color && (slot || surface != aa.color.get())) aa.finish(native);
    return native->lpVtbl->SetRenderTarget(native, slot, surface);
}

HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DDevice9* iface, IDirect3DSurface9* surface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    auto& aa = proxy->msaa;
    if (proxy->bloom) lu::change_depth(proxy->bloom, native, surface);
    if (aa.color && surface != aa.depth.get()) aa.finish(native);
    return native->lpVtbl->SetDepthStencilSurface(native, surface);
}

HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DDevice9* iface, IDirect3DSurface9* src, const RECT* src_rect,
                                     IDirect3DSurface9* dst, const RECT* dst_rect, D3DTEXTUREFILTERTYPE filter) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::touch_surface(proxy->bloom, native, proxy->msaa, src);
    proxy->msaa.surface_access(native, src);
    if (proxy->bloom) lu::touch_surface(proxy->bloom, native, proxy->msaa, dst);
    proxy->msaa.surface_access(native, dst);
    const auto status = native->lpVtbl->StretchRect(native, src, src_rect, dst, dst_rect, filter);
    return status;
}

HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DDevice9* iface, IDirect3DSurface9* src, IDirect3DSurface9* dst) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    if (proxy->bloom) lu::touch_surface(proxy->bloom, proxy->native, proxy->msaa, src);
    proxy->msaa.surface_access(proxy->native, src);
    return proxy->native->lpVtbl->GetRenderTargetData(proxy->native, src, dst);
}

HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DDevice9* iface, IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR color) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::touch_surface(proxy->bloom, native, proxy->msaa, surface);
    proxy->msaa.surface_access(native, surface);
    const auto status = native->lpVtbl->ColorFill(native,surface,rect,color);
    return status;
}

HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DDevice9* iface, IDirect3DSurface9* src, const RECT* rect,
                                        IDirect3DSurface9* dst, const POINT* point) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::touch_surface(proxy->bloom, native, proxy->msaa, src);
    proxy->msaa.surface_access(native, src);
    if (proxy->bloom) lu::touch_surface(proxy->bloom, native, proxy->msaa, dst);
    proxy->msaa.surface_access(native, dst);
    const auto status = native->lpVtbl->UpdateSurface(native,src,rect,dst,point);
    return status;
}


HRESULT STDMETHODCALLTYPE DrawPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitive(native, type, start, count);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                INT base, UINT min, UINT vertices, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    const auto status = native->lpVtbl->DrawIndexedPrimitive(native, type, base, min, vertices, start, count);
    if (proxy->bloom && SUCCEEDED(status))
        lu::record_emitter(proxy->bloom, native, type, base, min, vertices, start, count);
    return status;
}

HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                           UINT count, const void* verts, UINT stride) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitiveUP(native, type, count, verts, stride);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                  UINT min, UINT vertices, UINT count, const void* indices,
                                                  D3DFORMAT format, const void* verts, UINT stride) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawIndexedPrimitiveUP(native, type, min, vertices, count, indices, format, verts, stride);
}

#define DEVICE(slot) .slot = &Forward<DeviceProxy, &IDirect3DDevice9Vtbl::slot, decltype(IDirect3DDevice9Vtbl::slot)>::Call
IDirect3DDevice9Vtbl device_table{
    .QueryInterface = &DeviceQueryInterface, .AddRef = &AddRef<DeviceProxy>, .Release = &DeviceRelease,
    DEVICE(TestCooperativeLevel), DEVICE(GetAvailableTextureMem), DEVICE(EvictManagedResources),
    .GetDirect3D = &GetDirect3D,
    DEVICE(GetDeviceCaps), DEVICE(GetDisplayMode), DEVICE(GetCreationParameters),
    DEVICE(SetCursorProperties), DEVICE(SetCursorPosition), DEVICE(ShowCursor),
    DEVICE(CreateAdditionalSwapChain), DEVICE(GetSwapChain), DEVICE(GetNumberOfSwapChains),
    .Reset = &Reset, .Present = &Present, DEVICE(GetBackBuffer), DEVICE(GetRasterStatus),
    DEVICE(SetDialogBoxMode), DEVICE(SetGammaRamp), DEVICE(GetGammaRamp),
    DEVICE(CreateTexture), DEVICE(CreateVolumeTexture), DEVICE(CreateCubeTexture),
    DEVICE(CreateVertexBuffer), DEVICE(CreateIndexBuffer), DEVICE(CreateRenderTarget), DEVICE(CreateDepthStencilSurface),
    .UpdateSurface = &UpdateSurface, DEVICE(UpdateTexture), .GetRenderTargetData = &GetRenderTargetData, DEVICE(GetFrontBufferData),
    .StretchRect = &StretchRect, .ColorFill = &ColorFill, DEVICE(CreateOffscreenPlainSurface),
    .SetRenderTarget = &SetRenderTarget, DEVICE(GetRenderTarget), .SetDepthStencilSurface = &SetDepthStencilSurface, DEVICE(GetDepthStencilSurface),
    DEVICE(BeginScene), .EndScene = &EndScene, .Clear = &Clear,
    DEVICE(SetTransform), DEVICE(GetTransform), DEVICE(MultiplyTransform),
    DEVICE(SetViewport), DEVICE(GetViewport), DEVICE(SetMaterial), DEVICE(GetMaterial),
    DEVICE(SetLight), DEVICE(GetLight), DEVICE(LightEnable), DEVICE(GetLightEnable),
    DEVICE(SetClipPlane), DEVICE(GetClipPlane), DEVICE(SetRenderState), DEVICE(GetRenderState),
    DEVICE(CreateStateBlock), DEVICE(BeginStateBlock), DEVICE(EndStateBlock),
    DEVICE(SetClipStatus), DEVICE(GetClipStatus), DEVICE(GetTexture), DEVICE(SetTexture),
    DEVICE(GetTextureStageState), DEVICE(SetTextureStageState), DEVICE(GetSamplerState), DEVICE(SetSamplerState),
    DEVICE(ValidateDevice), DEVICE(SetPaletteEntries), DEVICE(GetPaletteEntries),
    DEVICE(SetCurrentTexturePalette), DEVICE(GetCurrentTexturePalette),
    DEVICE(SetScissorRect), DEVICE(GetScissorRect), DEVICE(SetSoftwareVertexProcessing), DEVICE(GetSoftwareVertexProcessing),
    DEVICE(SetNPatchMode), DEVICE(GetNPatchMode),
    .DrawPrimitive = &DrawPrimitive, .DrawIndexedPrimitive = &DrawIndexedPrimitive,
    .DrawPrimitiveUP = &DrawPrimitiveUP, .DrawIndexedPrimitiveUP = &DrawIndexedPrimitiveUP,
    DEVICE(ProcessVertices), DEVICE(CreateVertexDeclaration), DEVICE(SetVertexDeclaration), DEVICE(GetVertexDeclaration),
    DEVICE(SetFVF), DEVICE(GetFVF), DEVICE(CreateVertexShader), DEVICE(SetVertexShader), DEVICE(GetVertexShader),
    DEVICE(SetVertexShaderConstantF), DEVICE(GetVertexShaderConstantF), DEVICE(SetVertexShaderConstantI),
    DEVICE(GetVertexShaderConstantI), DEVICE(SetVertexShaderConstantB), DEVICE(GetVertexShaderConstantB),
    DEVICE(SetStreamSource), DEVICE(GetStreamSource), DEVICE(SetStreamSourceFreq), DEVICE(GetStreamSourceFreq),
    DEVICE(SetIndices), DEVICE(GetIndices), DEVICE(CreatePixelShader),
    DEVICE(SetPixelShader), DEVICE(GetPixelShader), DEVICE(SetPixelShaderConstantF), DEVICE(GetPixelShaderConstantF),
    DEVICE(SetPixelShaderConstantI), DEVICE(GetPixelShaderConstantI), DEVICE(SetPixelShaderConstantB), DEVICE(GetPixelShaderConstantB),
    DEVICE(DrawRectPatch), DEVICE(DrawTriPatch), DEVICE(DeletePatch), DEVICE(CreateQuery)
};
#undef DEVICE

HRESULT STDMETHODCALLTYPE CreateDevice(IDirect3D9* iface, UINT adapter, D3DDEVTYPE type, HWND window,
                                       DWORD behavior, D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** result) {
    auto* factory = ProxyOf<FactoryProxy>(iface);
    auto* native = factory->native;
    const auto status = native->lpVtbl->CreateDevice(native, adapter, type, window, behavior, parameters, result);
    if (SUCCEEDED(status) && result && *result) {
        if (auto* proxy = new (std::nothrow) DeviceProxy{{&device_table}, *result, factory}) {
            AddRef<FactoryProxy>(iface);
            *result = &proxy->iface;
        }
    }
    return status;
}

#define FACTORY(slot) .slot = &Forward<FactoryProxy, &IDirect3D9Vtbl::slot, decltype(IDirect3D9Vtbl::slot)>::Call
IDirect3D9Vtbl factory_table{
    .QueryInterface = &FactoryQueryInterface, .AddRef = &AddRef<FactoryProxy>, .Release = &FactoryRelease,
    FACTORY(RegisterSoftwareDevice), FACTORY(GetAdapterCount), FACTORY(GetAdapterIdentifier),
    FACTORY(GetAdapterModeCount), FACTORY(EnumAdapterModes), FACTORY(GetAdapterDisplayMode), FACTORY(CheckDeviceType),
    FACTORY(CheckDeviceFormat), FACTORY(CheckDeviceMultiSampleType), FACTORY(CheckDepthStencilMatch),
    FACTORY(CheckDeviceFormatConversion), FACTORY(GetDeviceCaps), FACTORY(GetAdapterMonitor),
    .CreateDevice = &CreateDevice
};
#undef FACTORY

} // namespace

extern "C" IDirect3D9* WINAPI LuDirect3DCreate9(UINT sdk_version) {
    const auto module = SystemD3D9();
    const auto create = module ? reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(module, "Direct3DCreate9")) : nullptr;
    if (!create) return nullptr;
    auto* native = create(sdk_version);
    static bool bloom = false, debug = false, gtao = false;
    static int aoDebug = 0;
    static const auto samples = ReadSettings(bloom, debug, gtao, aoDebug);
    if (!native || (!bloom && !gtao && samples == D3DMULTISAMPLE_NONE)) return native;
    auto* proxy = new (std::nothrow) FactoryProxy{{&factory_table}, native, samples, bloom, debug, gtao, aoDebug};
    return proxy ? &proxy->iface : native;
}
