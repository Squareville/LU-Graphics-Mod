#include "renderer.h"
#include "ownership.h"
#include "face_probe.h"
#include "hotkeys.h"
#include "lod.h"
#include "fov.h"
#include "../shared/mod_paths.h"
#include <atomic>
#include <string>

namespace {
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
    const lu::Settings* defaults;
    std::atomic<ULONG> references{1};
};

struct DeviceProxy {
    IDirect3DDevice9 iface;
    IDirect3DDevice9* native;
    FactoryProxy* factory;
    lu::Msaa msaa{};
    bool available = true;
    lu::Controls controls{*factory->defaults};
    wchar_t priorTitle[256]{};
    HWND inspectedWindow=nullptr;
    bool checkCapture = factory->defaults->debug.capture;
    void capture() {
        wchar_t path[MAX_PATH]{};
        auto name=lu::settingsPath(path);
        if (!lu::logsPath(path,name)) return;
        lu::start_trace(renderer,path);
    }
    lu::Renderer* renderer = nullptr;
    ~DeviceProxy() { lu::destroy_renderer(renderer); }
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
        if (lu::face::device==proxy->native) {
            lu::face::suspend();
            lu::face::device=nullptr;
            lu::face::enabled=false;
            lu::environment::configure(false,true);
            lu::probe::cache={};
        }
        if (proxy->controls.vanilla) lu::suspendCompanion(false);
        lu::fov::configure(nullptr);
        if (proxy->factory->defaults->lodDistance!=100) lu::lod::setDistance(100);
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
    // Finish the outgoing frame before changing how the next scene opens.
    if (lu::face::active) {
        ++lu::face::counts->presents;
        return D3D_OK;
    }
    const bool probes=proxy->controls.probesActive();
    if (probes) lu::face::presented();
    if (!proxy->controls.vanilla) lu::present_frame(proxy->renderer,native);
    proxy->msaa.finish(native);
    proxy->msaa.intermediateDepth.reset();

    const auto& defaults=*proxy->factory->defaults;
    const bool vanilla=proxy->controls.vanilla;
    const auto trace=proxy->controls.update(defaults);
    const bool nextProbes=proxy->controls.probesActive();
    if (vanilla!=proxy->controls.vanilla || probes!=nextProbes) {
        lu::environment::configure(nextProbes,proxy->controls.vanilla);
        if (probes && !nextProbes) lu::face::suspend();
    }
    if (defaults.lighting.ssr.environment) {
        lu::face::device=native;
        lu::face::enabled=nextProbes;
    }
    if (vanilla!=proxy->controls.vanilla) {
        lu::suspendCompanion(proxy->controls.vanilla);
        lu::lod::setDistance(proxy->controls.lodDistance(defaults));
        lu::fov::configure(proxy->controls.vanilla ? nullptr : &defaults);
    }
    if (trace==lu::TraceAction::stop) lu::stop_trace(proxy->renderer);
    if (trace==lu::TraceAction::start) proxy->capture();
    // Recreate lazily on the first scene clear after Ctrl+0 resumes rendering.
    if (!vanilla && proxy->controls.vanilla) {
        lu::destroy_renderer(proxy->renderer);
        proxy->renderer=nullptr;
        proxy->msaa={};
    }
    const bool inspecting=!proxy->controls.vanilla && proxy->controls.view.mode==lu::RenderView::casters;
    if (inspecting && !proxy->inspectedWindow) {
        D3DDEVICE_CREATION_PARAMETERS cp{};
        if (SUCCEEDED(native->lpVtbl->GetCreationParameters(native,&cp)) &&
            GetWindowTextW(cp.hFocusWindow,proxy->priorTitle,256))
            proxy->inspectedWindow=cp.hFocusWindow;
    } else if (!inspecting && proxy->inspectedWindow) {
        SetWindowTextW(proxy->inspectedWindow,proxy->priorTitle);
        proxy->inspectedWindow=nullptr;
    }
    return native->lpVtbl->Present(native, src, dst, window, dirty);
}

HRESULT STDMETHODCALLTYPE Reset(IDirect3DDevice9* iface, D3DPRESENT_PARAMETERS* parameters) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    proxy->msaa.finish(native, false);
    proxy->msaa = {};
    lu::destroy_renderer(proxy->renderer);
    proxy->renderer = nullptr;
    const auto status = native->lpVtbl->Reset(native, parameters);
    proxy->available = SUCCEEDED(status);
    return status;
}

HRESULT STDMETHODCALLTYPE Clear(IDirect3DDevice9* iface, DWORD count, const D3DRECT* rects, DWORD flags,
                               D3DCOLOR color, float z, DWORD stencil) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) {
        return native->lpVtbl->Clear(native,count,rects,flags,color,z,stencil);
    }
    // Both MSAA and all replay passes require a scene opened here.
    if (proxy->controls.vanilla) return native->lpVtbl->Clear(native,count,rects,flags,color,z,stencil);
    if (proxy->renderer) lu::before_clear(proxy->renderer, native, flags);
    proxy->msaa.before_clear(native, count, rects, flags, z);
    const auto status = native->lpVtbl->Clear(native, count, rects, flags, color, z, stencil);
    if (SUCCEEDED(status) && proxy->available) {
        const auto& defaults=*proxy->factory->defaults;
        if (defaults.needsRenderer()) {
            if (!proxy->renderer) proxy->renderer = lu::create_renderer(defaults);
            if (proxy->checkCapture && proxy->renderer) {
                proxy->checkCapture=false;
                proxy->capture();
            }
            lu::trace_target(proxy->renderer,native,"clear",0,nullptr,flags,count,z,stencil);
        }
        if (flags & (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER)) lu::cancel_scene(proxy->renderer);
        const bool world=proxy->renderer && defaults.needsWorld();
        if ((world || defaults.samples != D3DMULTISAMPLE_NONE) &&
            proxy->msaa.clear(native, defaults.samples, count, rects, flags, color, z, stencil) && world) {
            lu::begin_scene(proxy->renderer,native,proxy->msaa,proxy->controls);
        }
    }
    return status;
}

HRESULT STDMETHODCALLTYPE EndScene(IDirect3DDevice9* iface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) {
        return native->lpVtbl->EndScene(native);
    }
    lu::trace_target(proxy->renderer,native,"end");
    lu::finish_scene(proxy->renderer, native);
    const auto status = native->lpVtbl->EndScene(native);
    if (SUCCEEDED(status)) proxy->msaa.finish(native);
    return status;
}

HRESULT STDMETHODCALLTYPE SetRenderTarget(IDirect3DDevice9* iface, DWORD slot, IDirect3DSurface9* surface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) {
        return native->lpVtbl->SetRenderTarget(native,slot,surface);
    }
    auto& aa = proxy->msaa;
    if (proxy->renderer) lu::change_target(proxy->renderer, native, slot, surface);
    if (aa.color && (slot || surface != aa.color.get())) aa.finish(native);
    const auto status=native->lpVtbl->SetRenderTarget(native, slot, surface);
    if (SUCCEEDED(status)) lu::trace_target(proxy->renderer,native,"bind",slot);
    return status;
}

HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DDevice9* iface, IDirect3DSurface9* surface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) {
        return native->lpVtbl->SetDepthStencilSurface(native,surface);
    }
    auto& aa = proxy->msaa;
    if (proxy->renderer) lu::change_depth(proxy->renderer, native, surface);
    if (aa.color && surface != aa.depth.get()) aa.finish(native);
    const auto status=native->lpVtbl->SetDepthStencilSurface(native, surface);
    if (SUCCEEDED(status)) lu::trace_target(proxy->renderer,native,"depth");
    return status;
}

HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DDevice9* iface, IDirect3DSurface9* src, const RECT* src_rect,
                                     IDirect3DSurface9* dst, const RECT* dst_rect, D3DTEXTUREFILTERTYPE filter) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) return native->lpVtbl->StretchRect(native,src,src_rect,dst,dst_rect,filter);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, native, proxy->msaa, src);
    proxy->msaa.surface_access(native, src);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, native, proxy->msaa, dst);
    proxy->msaa.surface_access(native, dst);
    const auto status = native->lpVtbl->StretchRect(native, src, src_rect, dst, dst_rect, filter);
    if (SUCCEEDED(status)) {
        lu::trace_target(proxy->renderer,native,"copyFrom",0,src);
        lu::trace_target(proxy->renderer,native,"copyTo",0,dst);
    }
    return status;
}

HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DDevice9* iface, IDirect3DSurface9* src, IDirect3DSurface9* dst) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    if (lu::face::active) return proxy->native->lpVtbl->GetRenderTargetData(proxy->native,src,dst);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, proxy->native, proxy->msaa, src);
    proxy->msaa.surface_access(proxy->native, src);
    return proxy->native->lpVtbl->GetRenderTargetData(proxy->native, src, dst);
}

HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DDevice9* iface, IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR color) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) return native->lpVtbl->ColorFill(native,surface,rect,color);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, native, proxy->msaa, surface);
    proxy->msaa.surface_access(native, surface);
    const auto status = native->lpVtbl->ColorFill(native,surface,rect,color);
    return status;
}

HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DDevice9* iface, IDirect3DSurface9* src, const RECT* rect,
                                        IDirect3DSurface9* dst, const POINT* point) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (lu::face::active) return native->lpVtbl->UpdateSurface(native,src,rect,dst,point);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, native, proxy->msaa, src);
    proxy->msaa.surface_access(native, src);
    if (proxy->renderer) lu::touch_surface(proxy->renderer, native, proxy->msaa, dst);
    proxy->msaa.surface_access(native, dst);
    const auto status = native->lpVtbl->UpdateSurface(native,src,rect,dst,point);
    return status;
}


// Keep the native draw (including UP stream resets) and mask only its color.
struct CircleGuard {
    IDirect3DDevice9* d;
    DWORD color=0;
    explicit CircleGuard(DeviceProxy* proxy) : d(proxy->native) {
        if ((!proxy->controls.hideCircle && !proxy->controls.lighting.shadows.enabled) || !lu::circle_shadow(proxy->renderer,d)) return;
        DWORD mask=0;
        if (SUCCEEDED(d->lpVtbl->GetRenderState(d,D3DRS_COLORWRITEENABLE,&mask)) && mask &&
            SUCCEEDED(d->lpVtbl->SetRenderState(d,D3DRS_COLORWRITEENABLE,0))) color=mask;
    }
    ~CircleGuard() { if (color) d->lpVtbl->SetRenderState(d,D3DRS_COLORWRITEENABLE,color); }
};

HRESULT STDMETHODCALLTYPE DrawPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (!proxy->renderer && !lu::face::counts) {
        lu::Msaa::DrawGuard guard(proxy->msaa, native);
        return native->lpVtbl->DrawPrimitive(native,type,start,count);
    }
    if (lu::face::counts && lu::face::skipDraw()) return D3D_OK;
    if (lu::face::active) {
        return native->lpVtbl->DrawPrimitive(native,type,start,count);
    }
    if (proxy->renderer) lu::before_draw(proxy->renderer, native);
    if (proxy->renderer && proxy->factory->defaults->debug.tracingAllowed()) lu::trace_draw(proxy->renderer,native,"P",type,0,0,0,start,count,0);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitive(native, type, start, count);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                INT base, UINT min, UINT vertices, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (!proxy->renderer && !lu::face::counts) {
        lu::Msaa::DrawGuard guard(proxy->msaa, native);
        return native->lpVtbl->DrawIndexedPrimitive(native,type,base,min,vertices,start,count);
    }
    if (lu::face::counts && lu::face::skipDraw()) return D3D_OK;
    if (lu::face::active) {
        return native->lpVtbl->DrawIndexedPrimitive(native,type,base,min,vertices,start,count);
    }
    if (proxy->renderer) lu::before_draw(proxy->renderer, native);
    if (proxy->renderer && proxy->factory->defaults->debug.tracingAllowed()) lu::trace_draw(proxy->renderer,native,"I",type,base,min,vertices,start,count,0);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    const float radius=proxy->factory->defaults->bokehRadius;
    if (radius>0 && !proxy->controls.vanilla && proxy->renderer && type==D3DPT_TRIANGLELIST &&
        !base && !min && vertices==4 && !start && count==2 && lu::replace_blur(proxy->renderer,native,radius))
        return D3D_OK;
    const auto status = native->lpVtbl->DrawIndexedPrimitive(native, type, base, min, vertices, start, count);
    if (proxy->renderer && SUCCEEDED(status))
        lu::record_indexed(proxy->renderer, native, type, base, min, vertices, start, count);
    return status;
}

HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                           UINT count, const void* verts, UINT stride) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (!proxy->renderer && !lu::face::counts) {
        lu::Msaa::DrawGuard guard(proxy->msaa, native);
        return native->lpVtbl->DrawPrimitiveUP(native,type,count,verts,stride);
    }
    if (lu::face::counts && lu::face::skipDraw()) return D3D_OK;
    if (lu::face::active) {
        return native->lpVtbl->DrawPrimitiveUP(native,type,count,verts,stride);
    }
    if (proxy->renderer) lu::before_draw(proxy->renderer, native);
    if (proxy->renderer && proxy->factory->defaults->debug.tracingAllowed()) lu::trace_draw(proxy->renderer,native,"PUP",type,0,0,0,0,count,stride);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitiveUP(native, type, count, verts, stride);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                  UINT min, UINT vertices, UINT count, const void* indices,
                                                  D3DFORMAT format, const void* verts, UINT stride) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (!proxy->renderer && !lu::face::counts) {
        lu::Msaa::DrawGuard guard(proxy->msaa, native);
        return native->lpVtbl->DrawIndexedPrimitiveUP(native,type,min,vertices,count,indices,format,verts,stride);
    }
    if (lu::face::counts && lu::face::skipDraw()) return D3D_OK;
    if (lu::face::active) {
        return native->lpVtbl->DrawIndexedPrimitiveUP(native,type,min,vertices,count,indices,format,verts,stride);
    }
    if (proxy->renderer) lu::before_draw(proxy->renderer, native);
    if (proxy->renderer && proxy->factory->defaults->debug.tracingAllowed()) lu::trace_draw(proxy->renderer,native,"IUP",type,0,min,vertices,0,count,stride);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawIndexedPrimitiveUP(native, type, min, vertices, count, indices, format, verts, stride);
}

HRESULT STDMETHODCALLTYPE DrawRectPatch(IDirect3DDevice9* iface, UINT handle, const float* segments,
                                        const D3DRECTPATCH_INFO* info) {
    auto* proxy=ProxyOf<DeviceProxy>(iface);
    lu::before_draw(proxy->renderer,proxy->native);
    return proxy->native->lpVtbl->DrawRectPatch(proxy->native,handle,segments,info);
}

HRESULT STDMETHODCALLTYPE DrawTriPatch(IDirect3DDevice9* iface, UINT handle, const float* segments,
                                       const D3DTRIPATCH_INFO* info) {
    auto* proxy=ProxyOf<DeviceProxy>(iface);
    lu::before_draw(proxy->renderer,proxy->native);
    return proxy->native->lpVtbl->DrawTriPatch(proxy->native,handle,segments,info);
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
    .DrawRectPatch = &DrawRectPatch, .DrawTriPatch = &DrawTriPatch, DEVICE(DeletePatch), DEVICE(CreateQuery)
};
#undef DEVICE

HRESULT STDMETHODCALLTYPE CreateDevice(IDirect3D9* iface, UINT adapter, D3DDEVTYPE type, HWND window,
                                       DWORD behavior, D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** result) {
    auto* factory = ProxyOf<FactoryProxy>(iface);
    auto* native = factory->native;
    const auto status = native->lpVtbl->CreateDevice(native, adapter, type, window, behavior, parameters, result);
    if (SUCCEEDED(status) && result && *result) {
        if (auto* proxy = new (std::nothrow) DeviceProxy{{&device_table}, *result, factory}) {
            lu::fov::configure(factory->defaults);
            static const bool probe=[factory] {
                lu::environment::install(factory->defaults->lighting.ssr.environment);
                lu::face::install(factory->defaults->lighting.ssr.environment,factory->defaults->debug.hotkeys);
                return true;
            }();
            (void)probe;
            lu::environment::configure(proxy->controls.probesActive(),false);
            lu::lod::setDistance(factory->defaults->lodDistance);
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
    const auto& defaults=lu::startupSettings();
    if (!native || !defaults.active()) return native;
    auto* proxy = new (std::nothrow) FactoryProxy{{&factory_table}, native, &defaults};
    return proxy ? &proxy->iface : native;
}
