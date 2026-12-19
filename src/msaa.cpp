#include "msaa.h"

namespace lu {
namespace {
HRESULT bind(IDirect3DDevice9* device, IDirect3DSurface9* color, IDirect3DSurface9* depth,
             const D3DVIEWPORT9& viewport) {
    auto* api = device->lpVtbl;
    const auto detach = api->SetDepthStencilSurface(device, nullptr);
    const auto target = api->SetRenderTarget(device, 0, color);
    const auto stencil = api->SetDepthStencilSurface(device, depth);
    const auto view = api->SetViewport(device, &viewport);
    for (const auto status : {detach, target, stencil, view}) if (FAILED(status)) return status;
    return S_OK;
}

HRESULT sample_support(IDirect3DDevice9* device, D3DFORMAT color, D3DFORMAT depth, D3DMULTISAMPLE_TYPE samples) {
    auto* api = device->lpVtbl;
    D3DDEVICE_CREATION_PARAMETERS creation{};
    D3DPRESENT_PARAMETERS presentation{};
    D3DDISPLAYMODE display{};
    IDirect3DSwapChain9* chain = nullptr;
    if (FAILED(api->GetCreationParameters(device, &creation)) || FAILED(api->GetDisplayMode(device, 0, &display)) ||
        FAILED(api->GetSwapChain(device, 0, &chain)) || !chain) return D3DERR_NOTAVAILABLE;
    const Com<IDirect3DSwapChain9> chain_ref(chain);
    if (FAILED(chain->lpVtbl->GetPresentParameters(chain, &presentation))) return D3DERR_NOTAVAILABLE;
    IDirect3D9* factory = nullptr;
    if (FAILED(api->GetDirect3D(device, &factory)) || !factory) return D3DERR_NOTAVAILABLE;
    const Com<IDirect3D9> factory_ref(factory);
    auto* d3d = factory->lpVtbl;
    auto hr = d3d->CheckDepthStencilMatch(factory, creation.AdapterOrdinal, creation.DeviceType,
        display.Format, color, depth);
    for (auto format : {color, depth}) {
        DWORD levels = 0;
        if (FAILED(hr)) return hr;
        hr = d3d->CheckDeviceMultiSampleType(factory, creation.AdapterOrdinal, creation.DeviceType, format,
            presentation.Windowed, samples, &levels);
        if (SUCCEEDED(hr) && !levels) return D3DERR_NOTAVAILABLE;
    }
    return hr;
}

bool matches_target(const Com<IDirect3DSurface9>& surface,const D3DSURFACE_DESC& reference,D3DMULTISAMPLE_TYPE samples) {
    D3DSURFACE_DESC desc{};
    return surface && SUCCEEDED(surface->lpVtbl->GetDesc(surface.get(),&desc)) &&
        desc.Width == reference.Width && desc.Height == reference.Height && desc.Format == reference.Format &&
        desc.MultiSampleType == samples && desc.MultiSampleQuality == reference.MultiSampleQuality;
}

} // namespace

// One decision for replay and MSAA, including when samples are disabled.
bool Msaa::clear(IDirect3DDevice9* device, D3DMULTISAMPLE_TYPE samples, DWORD count,
    const D3DRECT* rects, DWORD flags, D3DCOLOR clear_color, float z, DWORD stencil) {
    constexpr auto all = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    if ((flags & all) != all || z != 1 || stencil) return false;
    auto* api = device->lpVtbl;
    IDirect3DSurface9 *current=nullptr, *back=nullptr;
    if (FAILED(api->GetRenderTarget(device,0,&current)) || !current) return false;
    Com<IDirect3DSurface9> target(current);
    D3DSURFACE_DESC c{};
    D3DVIEWPORT9 v{};
    if (FAILED(current->lpVtbl->GetDesc(current,&c)) || FAILED(api->GetViewport(device,&v)) ||
        v.X || v.Y || v.Width!=c.Width || v.Height!=c.Height) return false;
    if ((count || rects) && !(count==1 && rects && !rects->x1 && !rects->y1 &&
        rects->x2==LONG(c.Width) && rects->y2==LONG(c.Height))) return false;
    if (color) return current==color.get();
    if (FAILED(api->GetBackBuffer(device,0,0,D3DBACKBUFFER_TYPE_MONO,&back)) || !back) return false;
    Com<IDirect3DSurface9> screen(back);
    if (current!=back || intermediateDepth) {
        IDirect3DSurface9* depthSurface=nullptr;
        if (FAILED(api->GetDepthStencilSurface(device,&depthSurface)) || !depthSurface) return false;
        Com<IDirect3DSurface9> bound(depthSurface);
        if (current==back) {
            const bool composite=depthSurface==intermediateDepth.get();
            intermediateDepth.reset();
            if (composite) return false;
        } else {
            // Nimbus Rock draws the world into a screen-sized texture first.
            D3DSURFACE_DESC b{},ds{};
            if (FAILED(back->lpVtbl->GetDesc(back,&b)) || FAILED(depthSurface->lpVtbl->GetDesc(depthSurface,&ds)) ||
                c.Width!=b.Width || c.Height!=b.Height || c.Format!=b.Format || c.Format!=D3DFMT_X8R8G8B8 ||
                ds.Width!=c.Width || ds.Height!=c.Height || ds.Format!=D3DFMT_D24S8 ||
                c.MultiSampleType!=D3DMULTISAMPLE_NONE || ds.MultiSampleType!=D3DMULTISAMPLE_NONE) return false;
            IDirect3DTexture9* texture=nullptr;
            if (FAILED(current->lpVtbl->GetContainer(current,IID_IDirect3DTexture9,
                reinterpret_cast<void**>(&texture))) || !texture) return false;
            Com<IDirect3DTexture9> owner(texture);
            D3DSURFACE_DESC base{};
            if (FAILED(texture->lpVtbl->GetLevelDesc(texture,0,&base)) ||
                base.Width!=c.Width || base.Height!=c.Height) return false;
            intermediateDepth=std::move(bound);
        }
    }
    if (samples!=D3DMULTISAMPLE_NONE && !unavailable)
        install(device,current,samples,clear_color);
    return true;
}

HRESULT Msaa::install(IDirect3DDevice9* device, IDirect3DSurface9* target, D3DMULTISAMPLE_TYPE samples,
                           D3DCOLOR clear_color) {
    auto* api = device->lpVtbl;
    D3DSURFACE_DESC c{}, d{};
    D3DVIEWPORT9 viewport{};
    IDirect3DSurface9* original_depth = nullptr;
    if (FAILED(api->GetDepthStencilSurface(device, &original_depth)) || !original_depth) return D3DERR_NOTFOUND;
    Com<IDirect3DSurface9> original_depth_ref(original_depth);
    if (FAILED(target->lpVtbl->GetDesc(target, &c)) || FAILED(original_depth->lpVtbl->GetDesc(original_depth, &d)) ||
        FAILED(api->GetViewport(device, &viewport)) || c.Format != D3DFMT_X8R8G8B8 || d.Format != D3DFMT_D24S8 ||
        c.MultiSampleType != D3DMULTISAMPLE_NONE || d.MultiSampleType != D3DMULTISAMPLE_NONE ||
        c.Width != d.Width || c.Height != d.Height || viewport.X || viewport.Y ||
        viewport.Width != c.Width || viewport.Height != c.Height) return D3DERR_NOTAVAILABLE;
    D3DCAPS9 caps{};
    if (FAILED(api->GetDeviceCaps(device, &caps)) || caps.PixelShaderVersion < D3DPS_VERSION(3, 0))
        return D3DERR_NOTAVAILABLE;
    for (DWORD slot = 1; slot < caps.NumSimultaneousRTs; ++slot) {
        IDirect3DSurface9* other = nullptr;
        api->GetRenderTarget(device, slot, &other);
        const Com<IDirect3DSurface9> other_ref(other);
        if (other) return D3DERR_NOTAVAILABLE;
    }
    if (!matches_target(cached_color,c,samples) || !matches_target(cached_depth,d,samples)) {
        auto hr = sample_support(device,c.Format,d.Format,samples);
        if (FAILED(hr)) { unavailable = true; return hr; }
        IDirect3DSurface9 *sampled_color = nullptr, *sampled_depth = nullptr;
        hr = api->CreateRenderTarget(device,c.Width,c.Height,c.Format,samples,0,FALSE,&sampled_color,nullptr);
        Com<IDirect3DSurface9> next_color(sampled_color);
        if (SUCCEEDED(hr)) hr = api->CreateDepthStencilSurface(device,d.Width,d.Height,d.Format,samples,0,FALSE,&sampled_depth,nullptr);
        if (FAILED(hr)) return hr;
        cached_color = std::move(next_color);
        cached_depth.reset(sampled_depth);
    }
    auto hr = bind(device,cached_color.get(),cached_depth.get(),viewport);
    if (SUCCEEDED(hr)) hr = api->Clear(device, 0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
        clear_color, 1.0f, 0);
    if (FAILED(hr)) {
        const auto restored = bind(device, target, original_depth, viewport);
        return FAILED(restored) ? restored : hr;
    }
    target->lpVtbl->AddRef(target);
    stock_color.reset(target);
    stock_depth = std::move(original_depth_ref);
    color = std::move(cached_color);
    depth = std::move(cached_depth);
    stock_viewport = viewport;
    return S_OK;
}

// LU clears depth between the world and the UI within the same BeginScene.
// Finish world effects first, then let LU clear and mask on its original pair.
void Msaa::before_clear(IDirect3DDevice9* device, DWORD count, const D3DRECT* rects, DWORD flags, float z) {
    if (!color || flags != D3DCLEAR_ZBUFFER || z != 1) return;
    const auto width = stock_viewport.Width, height = stock_viewport.Height;
    if ((count || rects) && !(count == 1 && rects && !rects->x1 && !rects->y1 &&
        rects->x2 == LONG(width) && rects->y2 == LONG(height))) return;
    auto* api = device->lpVtbl;
    D3DVIEWPORT9 view{};
    RECT scissor{};
    DWORD clipped = 0;
    if (FAILED(api->GetViewport(device, &view)) || view.X || view.Y || view.Width != width ||
        view.Height != height || FAILED(api->GetScissorRect(device, &scissor)) ||
        FAILED(api->GetRenderState(device, D3DRS_SCISSORTESTENABLE, &clipped))) return;
    if (clipped && (scissor.left || scissor.top || scissor.right != LONG(width) ||
        scissor.bottom != LONG(height))) return;
    stock_viewport = view;
    finish(device);
    api->SetScissorRect(device, &scissor);
}

// Return to single-sample rendering before the UI and native effects.
HRESULT Msaa::finish(IDirect3DDevice9* device, bool resolve) {
    if (!color) return S_FALSE;
    auto hr = bind(device, stock_color.get(), stock_depth.get(), stock_viewport);
    if (SUCCEEDED(hr) && resolve) hr = device->lpVtbl->StretchRect(device, color.get(), nullptr,
        stock_color.get(), nullptr, D3DTEXF_NONE);
    cached_color = std::move(color);
    cached_depth = std::move(depth);
    stock_color.reset();
    stock_depth.reset();
    if (FAILED(hr)) unavailable = true;
    return hr;
}

// State blocks can disable raster AA between draws. Preserve explicit sample masks.
Msaa::DrawGuard::DrawGuard(const Msaa& scene, IDirect3DDevice9* device) : device(device) {
    DWORD enabled = 0;
    auto* api = device->lpVtbl;
    if (scene.color && SUCCEEDED(api->GetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, &enabled)) && !enabled)
        restore = SUCCEEDED(api->SetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, TRUE));
}

Msaa::DrawGuard::~DrawGuard() {
    if (restore) device->lpVtbl->SetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, FALSE);
}
} // namespace lu
