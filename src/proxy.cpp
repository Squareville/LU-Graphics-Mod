#include "bloom.h"
#include "keyboard.h"
#include "mod_paths.h"
#include "ownership.h"
#include <atomic>
#include <string>

namespace {
struct Diagnostics {
    bool hotkeys=true, capture=false, emission=false, hideCircles=false;
    lu::AoView view=lu::AoView::normal;
    bool tracingAllowed() const { return capture || hotkeys; }
    bool needsReplay() const { return capture || hideCircles || view!=lu::AoView::normal; }
};

D3DMULTISAMPLE_TYPE ReadSettings(bool& bloom, Diagnostics& debug, bool& gtao, lu::ShadowSettings& shadows, float& bleed, float& aoStrength) {
    wchar_t path[MAX_PATH]{}, dev[MAX_PATH]{}, value[16]{};
    auto* file=lu::settingsPath(path);
    if (!file || !lu::debugPath(dev)) return D3DMULTISAMPLE_NONE;

    auto enabled=[&](const wchar_t* section) {
        return GetPrivateProfileIntW(section,L"Enabled",1,path)==1;
    };
    auto option=[&](const wchar_t* section,const wchar_t* key,UINT fallback,UINT low,UINT high) {
        UINT v=GetPrivateProfileIntW(section,key,fallback,path);
        return v>=low && v<=high ? v : fallback;
    };
    auto percent=[&](const wchar_t* section,const wchar_t* key,UINT fallback) {
        return .01f*option(section,key,fallback,0,100);
    };
    bloom=enabled(L"Bloom");
    gtao=enabled(L"GTAO");
    aoStrength=percent(L"GTAO",L"Strength",70);
    bleed=gtao ? percent(L"GTAO",L"ColorBleed",100) : 0.f;

    auto& lights=shadows.lights;
    lights.enabled=enabled(L"Lights");
    if (lights.enabled) {
        static lu::LightCatalog catalog;
        try {
            catalog.load(path);
            lights.catalog=&catalog;
        } catch (...) { lights={}; }
    }
    auto& ssr=shadows.ssr;
    ssr.enabled=enabled(L"SSR");
    ssr.fullResolution=option(L"SSR",L"FullResolution",0,0,1)==1;
    ssr.strength=percent(L"SSR",L"Strength",50);
    ssr.grazing=percent(L"SSR",L"GrazingStrength",50);
    ssr.plastic=percent(L"SSR",L"Roughness",40);
    ssr.polished=percent(L"SSR",L"PolishedMetal",10);
    ssr.brushed=percent(L"SSR",L"BrushedMetal",55);
    ssr.distance=float(option(L"SSR",L"MaxDistance",40,1,1024));
    ssr.quality=option(L"SSR",L"Quality",2,1,3);
    auto& spec=shadows.specular;
    spec.enabled=enabled(L"AmbientSpecular");
    spec.exponent=float(option(L"AmbientSpecular",L"Exponent",96,1,1024));
    spec.strength=percent(L"AmbientSpecular",L"Strength",25);
    shadows.enabled=enabled(L"Shadows");

    using lu::AoView;
    auto preview=[&](const wchar_t* key,UINT limit) {
        auto v=GetPrivateProfileIntW(L"Debug",key,0,dev);
        return v<=limit ? v : 0u;
    };
    debug.hotkeys=GetPrivateProfileIntW(L"Debug",L"Hotkeys",1,dev)==1;
    shadows.inspectorHotkey=debug.hotkeys;
    debug.capture=GetPrivateProfileIntW(L"Logging",L"Capture",0,dev)==1;
    debug.hideCircles=!shadows.enabled && preview(L"HideCircles",1);
    const auto ao=gtao ? preview(L"GTAO",bleed>0 ? 3 : 2) : 0u;
    const auto shadow=preview(L"Shadows",3);
    if (lights.enabled && (lights.debug=preview(L"Lights",5))!=0) debug.view=AoView::lights;
    else if (ssr.enabled && (ssr.debug=preview(L"SSR",6))!=0) debug.view=AoView::reflection;
    else if (spec.enabled && preview(L"AmbientSpecular",1)) debug.view=AoView::specular;
    else if (shadow==1) debug.view=AoView::casters;
    else if (shadow==2 && shadows.enabled) debug.view=AoView::shadow;
    else if (shadow==3) debug.view=AoView::normals;
    else if (ao==1) debug.view=AoView::isolated;
    else if (ao==2) debug.view=AoView::fresnel;
    else if (ao==3) debug.view=AoView::bounce;
    else debug.emission=bloom && preview(L"Bloom",1);

    auto distance=[&](const wchar_t* key,float fallback) {
        wchar_t text[32]{};
        auto count=GetPrivateProfileStringW(L"Shadows",key,L"",text,32,path);
        if (!count || count>=31) return fallback;
        unsigned result=0;
        for (auto c:text) {
            if (!c) break;
            if (c<L'0' || c>L'9' || result>(UINT_MAX-unsigned(c-L'0'))/10) return fallback;
            result=result*10+unsigned(c-L'0');
        }
        return result ? float(result) : fallback;
    };
    shadows.distance=distance(L"Distance",shadows.distance);
    shadows.frontendDistance=distance(L"FrontendDistance",shadows.frontendDistance);
    wchar_t casterPath[MAX_PATH+std::size(L"ShadowCasters.ini")]{};
    wcsncpy_s(casterPath,path,file-path);
    if (wcscat_s(casterPath,L"ShadowCasters.ini")) return D3DMULTISAMPLE_NONE;
    auto caster=[&](const wchar_t* name) {
        return GetPrivateProfileIntW(L"ShadowCasters",name,1,casterPath)==1;
    };
    shadows.groups={caster(L"Characters"),caster(L"Smashables"),caster(L"Vehicles"),caster(L"Misc")};
    if (shadows.enabled || debug.hotkeys || debug.view==AoView::casters) {
        static lu::Catalog catalog;
        try { catalog.load(casterPath); shadows.catalog=&catalog; }
        catch (const std::bad_alloc&) { shadows.catalog=nullptr; }
    }
    GetPrivateProfileStringW(L"Shadows", L"Filter", L"PCSS", value, 16, path);
    shadows.pcss = _wcsicmp(value,L"PCF") != 0;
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
    bool bloom;
    Diagnostics debug;
    bool gtao;
    lu::ShadowSettings shadows;
    float bleed, aoStrength;
    bool needsReplay() const {
        return gtao || shadows.enabled || shadows.lights.enabled || shadows.ssr.enabled ||
               shadows.specular.enabled || debug.needsReplay();
    }
    std::atomic<ULONG> references{1};
};

struct DeviceProxy {
    IDirect3DDevice9 iface;
    IDirect3DDevice9* native;
    FactoryProxy* factory;
    lu::Msaa msaa{};
    bool available = true;
    bool vanilla=false, keyZero=false;
    bool showEmission = factory->debug.emission;
    bool hideCircle = factory->debug.hideCircles;
    lu::ShadowSettings shadows = factory->shadows;
    bool f1 = false, f2 = false;
    bool f4 = false, f5 = false;
    bool f6 = false, f7 = false, f12 = false;
    wchar_t priorTitle[256]{};
    HWND inspectedWindow=nullptr;
    bool checkCapture = factory->debug.capture;
    void capture() {
        wchar_t path[MAX_PATH]{};
        auto name=lu::settingsPath(path);
        if (!lu::logsPath(path,name)) return;
        lu::start_trace(bloom,path);
    }
    bool bleedEnabled=true, keyBleed=false, keyIndirect=false;
    bool keyReflection=false, keyReflectionView=false;
    bool keyLight=false, keyLightView=false;
    bool keySpecular=false, keyHighlight=false;
    lu::AoView aoView = factory->debug.view;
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
    // Finish the outgoing frame before changing how the next scene opens.
    if (!proxy->vanilla) lu::present_bloom(proxy->bloom,native);
    proxy->msaa.finish(native);
    proxy->msaa.intermediateDepth.reset();

    const bool focused=lu::gameFocused();
    auto pressed = [&](int key, bool& previous) {
        const bool down = focused && lu::keyDown(key);
        const bool trigger = down && !previous && lu::keyDown(VK_CONTROL);
        previous = down;
        return trigger;
    };
    if (pressed('0',proxy->keyZero)) {
        proxy->vanilla=!proxy->vanilla;
        if (proxy->vanilla) lu::stop_trace(proxy->bloom);
    }
    if (!proxy->vanilla && proxy->factory->debug.hotkeys) {
        using lu::AoView;
        if (proxy->factory->shadows.lights.enabled) {
            auto& lights=proxy->shadows.lights;
            if (pressed('L',proxy->keyLight)) {
                if (lu::keyDown(VK_SHIFT)) {
                    try { lights.catalog->reload(); } catch (...) {}
                } else {
                    proxy->showEmission=false;
                    proxy->aoView=AoView::normal;
                    lights.enabled=!lights.enabled;
                }
            }
            if (pressed('Y',proxy->keyLightView)) {
                proxy->showEmission=false;
                lights.debug=proxy->aoView==AoView::lights ? (lights.debug+1)%6 : 1;
                proxy->aoView=lights.debug ? AoView::lights : AoView::normal;
            }
        }
        if (proxy->factory->shadows.ssr.enabled) {
            auto& ssr=proxy->shadows.ssr;
            if (pressed('R',proxy->keyReflection)) {
                proxy->showEmission=false;
                proxy->aoView=AoView::normal;
                ssr.enabled=!ssr.enabled;
            }
            if (pressed('T',proxy->keyReflectionView)) {
                proxy->showEmission=false;
                ssr.debug=proxy->aoView==AoView::reflection ? (ssr.debug+1)%7 : 1;
                proxy->aoView=ssr.debug ? AoView::reflection : AoView::normal;
            }
        }
        if (proxy->factory->shadows.specular.enabled) {
            if (pressed('J',proxy->keySpecular)) {
                proxy->showEmission=false;
                proxy->aoView=proxy->aoView==AoView::specular ? AoView::normal : AoView::specular;
            }
            if (pressed('K',proxy->keyHighlight)) {
                proxy->showEmission=false;
                proxy->aoView=AoView::normal;
                proxy->shadows.specular.enabled=!proxy->shadows.specular.enabled;
            }
        }
        if (proxy->factory->bleed>0) {
            if (pressed('B',proxy->keyBleed)) {
                proxy->showEmission=false;
                proxy->aoView=AoView::normal;
                proxy->bleedEnabled=!proxy->bleedEnabled;
            }
            if (pressed('I',proxy->keyIndirect)) {
                proxy->showEmission=false;
                proxy->aoView=proxy->aoView==AoView::bounce ? AoView::normal : AoView::bounce;
            }
        }
        if (pressed(VK_F12,proxy->f12)) proxy->capture();
        if (pressed(VK_F1,proxy->f1))
            proxy->shadows.receiverPlane=!proxy->shadows.receiverPlane;
        if (pressed(VK_F2,proxy->f2)) {
            proxy->showEmission=false;
            proxy->hideCircle=false;
            proxy->aoView=proxy->aoView==AoView::normals ? AoView::normal : AoView::normals;
        }
        if (pressed(VK_F4,proxy->f4))
            proxy->shadows.pcss=!proxy->shadows.pcss;
        if (proxy->shadows.enabled && pressed(VK_F5,proxy->f5)) {
            proxy->showEmission=false;
            proxy->hideCircle=false;
            proxy->aoView=proxy->aoView==AoView::shadow ? AoView::normal : AoView::shadow;
        }
        if (pressed(VK_F7,proxy->f7)) {
            proxy->showEmission=false;
            proxy->hideCircle=false;
            proxy->aoView=proxy->aoView==AoView::casters ? AoView::normal : AoView::casters;
        }
        if (pressed(VK_F6,proxy->f6)) {
            proxy->showEmission=false;
            proxy->aoView=AoView::normal;
            if (proxy->factory->shadows.enabled) proxy->shadows.enabled=!proxy->shadows.enabled;
            else proxy->hideCircle=!proxy->hideCircle;
        }
        if (proxy->factory->gtao && pressed(VK_F8,proxy->f8)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::applied ? AoView::coverage :
                            proxy->aoView == AoView::coverage ? AoView::fresnel :
                            proxy->aoView == AoView::fresnel ? AoView::normal : AoView::applied;
        }
        if (proxy->factory->bloom && pressed(VK_F9,proxy->f9)) {
            proxy->showEmission = !proxy->showEmission;
            proxy->aoView = AoView::normal;
        }
        if (proxy->factory->gtao && pressed(VK_F10,proxy->f10)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::isolated ? AoView::normal : AoView::isolated;
        }
        if (proxy->factory->gtao && pressed(VK_F11,proxy->f11)) {
            proxy->showEmission = false;
            proxy->aoView = proxy->aoView == AoView::bypass ? AoView::normal : AoView::bypass;
        }
    }
    const bool inspecting=!proxy->vanilla && proxy->aoView==lu::AoView::casters;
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
    // Both MSAA and all replay passes require a scene opened here.
    if (proxy->vanilla) return native->lpVtbl->Clear(native,count,rects,flags,color,z,stencil);
    if (proxy->bloom) lu::before_clear(proxy->bloom, native, flags);
    const auto status = native->lpVtbl->Clear(native, count, rects, flags, color, z, stencil);
    if (SUCCEEDED(status) && proxy->available) {
        if (proxy->factory->bloom || proxy->factory->needsReplay()) {
            if (!proxy->bloom) proxy->bloom = lu::create_bloom(proxy->factory->bloom, proxy->factory->needsReplay());
            if (proxy->checkCapture && proxy->bloom) {
                proxy->checkCapture=false;
                proxy->capture();
            }
            lu::trace_target(proxy->bloom,native,"clear",0,nullptr,flags,count,z,stencil);
        }
        if (flags & (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER)) lu::cancel_bloom(proxy->bloom);
        if ((proxy->bloom || proxy->factory->samples != D3DMULTISAMPLE_NONE) &&
            proxy->msaa.clear(native, proxy->factory->samples, count, rects, flags, color, z, stencil) && proxy->bloom) {
            auto settings=proxy->shadows;
            auto view=proxy->aoView;
            // Hidden equipment can still expose transforms in character select.
            if (settings.lights.active() && lu::frontendActive()==1) {
                settings.lights={};
                if (view==lu::AoView::lights) view=lu::AoView::normal;
            }
            lu::begin_bloom(proxy->bloom, native, proxy->msaa, proxy->showEmission,
                !proxy->factory->gtao && view==lu::AoView::normal ? lu::AoView::bypass : view, settings,
                proxy->bleedEnabled || proxy->aoView==lu::AoView::bounce ? proxy->factory->bleed : 0.f, proxy->factory->aoStrength);
        }
    }
    return status;
}

HRESULT STDMETHODCALLTYPE EndScene(IDirect3DDevice9* iface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    lu::trace_target(proxy->bloom,native,"end");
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
    const auto status=native->lpVtbl->SetRenderTarget(native, slot, surface);
    if (SUCCEEDED(status)) lu::trace_target(proxy->bloom,native,"bind",slot);
    return status;
}

HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DDevice9* iface, IDirect3DSurface9* surface) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    auto& aa = proxy->msaa;
    if (proxy->bloom) lu::change_depth(proxy->bloom, native, surface);
    if (aa.color && surface != aa.depth.get()) aa.finish(native);
    const auto status=native->lpVtbl->SetDepthStencilSurface(native, surface);
    if (SUCCEEDED(status)) lu::trace_target(proxy->bloom,native,"depth");
    return status;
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
    if (SUCCEEDED(status)) {
        lu::trace_target(proxy->bloom,native,"copyFrom",0,src);
        lu::trace_target(proxy->bloom,native,"copyTo",0,dst);
    }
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


// Keep the native draw (including UP stream resets) and mask only its color.
struct CircleGuard {
    IDirect3DDevice9* d;
    DWORD color=0;
    explicit CircleGuard(DeviceProxy* proxy) : d(proxy->native) {
        if ((!proxy->hideCircle && !proxy->shadows.enabled) || !lu::circle_shadow(proxy->bloom,d)) return;
        DWORD mask=0;
        if (SUCCEEDED(d->lpVtbl->GetRenderState(d,D3DRS_COLORWRITEENABLE,&mask)) && mask &&
            SUCCEEDED(d->lpVtbl->SetRenderState(d,D3DRS_COLORWRITEENABLE,0))) color=mask;
    }
    ~CircleGuard() { if (color) d->lpVtbl->SetRenderState(d,D3DRS_COLORWRITEENABLE,color); }
};

HRESULT STDMETHODCALLTYPE DrawPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom && proxy->factory->debug.tracingAllowed()) lu::trace_draw(proxy->bloom,native,"P",type,0,0,0,start,count,0);
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitive(native, type, start, count);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                INT base, UINT min, UINT vertices, UINT start, UINT count) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom && proxy->factory->debug.tracingAllowed()) lu::trace_draw(proxy->bloom,native,"I",type,base,min,vertices,start,count,0);
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    CircleGuard circle(proxy);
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
    if (proxy->bloom && proxy->factory->debug.tracingAllowed()) lu::trace_draw(proxy->bloom,native,"PUP",type,0,0,0,0,count,stride);
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawPrimitiveUP(native, type, count, verts, stride);
}

HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(IDirect3DDevice9* iface, D3DPRIMITIVETYPE type,
                                                  UINT min, UINT vertices, UINT count, const void* indices,
                                                  D3DFORMAT format, const void* verts, UINT stride) {
    auto* proxy = ProxyOf<DeviceProxy>(iface);
    auto* native = proxy->native;
    if (proxy->bloom && proxy->factory->debug.tracingAllowed()) lu::trace_draw(proxy->bloom,native,"IUP",type,0,min,vertices,0,count,stride);
    if (proxy->bloom) lu::before_draw(proxy->bloom, native);
    CircleGuard circle(proxy);
    lu::Msaa::DrawGuard guard(proxy->msaa, native);
    return native->lpVtbl->DrawIndexedPrimitiveUP(native, type, min, vertices, count, indices, format, verts, stride);
}

HRESULT STDMETHODCALLTYPE DrawRectPatch(IDirect3DDevice9* iface, UINT handle, const float* segments,
                                        const D3DRECTPATCH_INFO* info) {
    auto* proxy=ProxyOf<DeviceProxy>(iface);
    lu::before_draw(proxy->bloom,proxy->native);
    return proxy->native->lpVtbl->DrawRectPatch(proxy->native,handle,segments,info);
}

HRESULT STDMETHODCALLTYPE DrawTriPatch(IDirect3DDevice9* iface, UINT handle, const float* segments,
                                       const D3DTRIPATCH_INFO* info) {
    auto* proxy=ProxyOf<DeviceProxy>(iface);
    lu::before_draw(proxy->bloom,proxy->native);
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
    static bool bloom = false, gtao = false;
    static Diagnostics debug;
    static lu::ShadowSettings shadows;
    static float bleed=0, aoStrength=.5f;
    static const auto samples = ReadSettings(bloom, debug, gtao, shadows, bleed, aoStrength);
    if (!native || (!bloom && !gtao && !shadows.lights.enabled && !shadows.ssr.enabled && !shadows.specular.enabled && !shadows.enabled && !debug.needsReplay() && samples == D3DMULTISAMPLE_NONE)) return native;
    auto* proxy = new (std::nothrow) FactoryProxy{{&factory_table}, native, samples, bloom, debug, gtao, shadows, bleed, aoStrength};
    return proxy ? &proxy->iface : native;
}
