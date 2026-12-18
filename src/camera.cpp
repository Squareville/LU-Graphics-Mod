#include "camera.h"
#include <algorithm>
#include <cmath>

namespace lu {
namespace {
#include "CameraEffects.h"
#include "BokehVS.h"
#include "BokehPS.h"
}

bool Camera::drawBokeh(IDirect3DDevice9* d,float scale,float& radius) {
    auto a=d->lpVtbl;
    IDirect3DBaseTexture9* texture=nullptr;
    if (FAILED(a->GetTexture(d,0,&texture)) || !texture) return false;
    Com<IDirect3DBaseTexture9> source(texture);
    if (texture->lpVtbl->GetType(texture)!=D3DRTYPE_TEXTURE) return false;
    auto map=reinterpret_cast<IDirect3DTexture9*>(texture);
    D3DSURFACE_DESC desc{};
    D3DVIEWPORT9 view{};
    if (FAILED(map->lpVtbl->GetLevelDesc(map,0,&desc)) || !(desc.Usage&D3DUSAGE_RENDERTARGET) ||
        FAILED(a->GetViewport(d,&view)) || view.X || view.Y ||
        view.Width!=desc.Width || view.Height!=desc.Height) return false;

    // The native preshader has already multiplied c8-c15 by the animated
    // intensity. Measure in pixels so the aperture stays circular on widescreen.
    float offsets[8][4]{};
    if (FAILED(a->GetPixelShaderConstantF(d,8,offsets[0],8))) return false;
    for (auto& offset:offsets) {
        const float reach=std::hypot(offset[0]*desc.Width,offset[1]*desc.Height);
        if (!std::isfinite(reach)) return false;
        radius=std::max(radius,reach);
    }
    radius*=scale;
    if (!radius || !std::isfinite(radius)) return false;
    if (!bokehVS) {
        IDirect3DVertexShader9* vs=nullptr;
        if (FAILED(a->CreateVertexShader(d,reinterpret_cast<const DWORD*>(BokehVS),&vs))) return false;
        bokehVS.reset(vs);
    }
    if (!bokehPS && FAILED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(BokehPS),bokehPS))) return false;

    IDirect3DStateBlock9* block=nullptr;
    if (FAILED(a->CreateStateBlock(d,D3DSBT_ALL,&block))) return false;
    Com<IDirect3DStateBlock9> saved(block);
    const float size[]={radius/desc.Width,radius/desc.Height,0,0};
    const bool drawn=SUCCEEDED(a->SetVertexShader(d,bokehVS.get())) &&
        SUCCEEDED(a->SetPixelShader(d,bokehPS.get())) &&
        SUCCEEDED(a->SetPixelShaderConstantF(d,16,size,1)) &&
        SUCCEEDED(a->SetSamplerState(d,0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR)) &&
        SUCCEEDED(a->SetSamplerState(d,0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) &&
        SUCCEEDED(a->SetSamplerState(d,0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP)) &&
        SUCCEEDED(a->SetSamplerState(d,0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP)) &&
        SUCCEEDED(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2));
    block->lpVtbl->Apply(block);
    return drawn;
}

HRESULT Camera::render(IDirect3DDevice9* device, IDirect3DSurface9* color, IDirect3DSurface9* depth) {
    auto api=device->lpVtbl;
    D3DSURFACE_DESC desc{};
    auto hr=color->lpVtbl->GetDesc(color,&desc);
    if (FAILED(hr)) return hr;
    if (!shader && FAILED(hr=create_pixel_shader(device,reinterpret_cast<const DWORD*>(CameraEffects),shader)))
        return hr;
    D3DSURFACE_DESC cached{};
    if (!input.surface || FAILED(input.surface->lpVtbl->GetDesc(input.surface.get(),&cached)) ||
        cached.Width!=desc.Width || cached.Height!=desc.Height || cached.Format!=desc.Format) {
        TextureTarget next;
        hr=create_texture_target(device,desc.Width,desc.Height,next,desc.Format);
        if (FAILED(hr)) return hr;
        input=std::move(next);
    }
    // Resolve once for all camera effects. Leave native depth and alpha untouched.
    hr=api->StretchRect(device,color,nullptr,input.surface.get(),nullptr,D3DTEXF_NONE);
    if (FAILED(hr)) return hr;
    D3DVIEWPORT9 view{};
    if (FAILED(hr=api->GetViewport(device,&view))) return hr;
    IDirect3DStateBlock9* block=nullptr;
    if (FAILED(hr=api->CreateStateBlock(device,D3DSBT_ALL,&block))) return hr;
    Com<IDirect3DStateBlock9> saved(block);
    // One grain cell per pixel at 1080p and 100% size. Keep the seed
    // constant across scenes within the same presented frame.
    const float cells=1080.f/settings.grainSize;
    const float seed=float((frameIndex*2654435769u)>>16)/65536.f;
    const float params[]={settings.vignette,settings.radius,settings.softness,settings.aberration,
                          settings.grain,seed,cells*desc.Width/desc.Height,cells};
    const auto filter=settings.aberration>0 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
    hr=draw_pixel_pass(device,color,desc.Width,desc.Height,shader.get(),input.texture.get(),filter,params);
    for (auto status : {api->SetDepthStencilSurface(device,depth),block->lpVtbl->Apply(block),
                        api->SetViewport(device,&view)})
        if (SUCCEEDED(hr) && FAILED(status)) hr=status;
    return hr;
}
} // namespace lu
