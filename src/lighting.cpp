#include "lighting.h"
#include <algorithm>

namespace lu {
HRESULT LightingFrame::resolveScene() const {
    auto& scene=targets.scene;
    if (!scene.surface && FAILED(create_texture_target(device,geometry.width,geometry.height,scene))) return E_FAIL;
    return device->lpVtbl->StretchRect(device,color,nullptr,scene.surface.get(),nullptr,D3DTEXF_NONE);
}

void Lighting::releaseTargets() {
    targets={};
    shadow.releaseTargets();
    gtao.releaseTargets();
    reflections.releaseTargets();
}

void Lighting::present() {
    if (targets.coverage.surface && ++idle_frames>=120) releaseTargets();
}

HRESULT Lighting::prepareTargets(IDirect3DDevice9* d,const D3DSURFACE_DESC& desc,bool coverageOnly) {
    HRESULT hr;
    const UINT w = desc.Width, h = desc.Height;
    if (targets.coverage.width==w && targets.coverage.height==h && (coverageOnly || targets.raw.surface)) return S_OK;
    releaseTargets();
    LightingTargets next;
    auto* api = d->lpVtbl;
    IDirect3DTexture9* texture = nullptr;
    constexpr auto intz = static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z'));
    hr = api->CreateTexture(d,w,h,1,D3DUSAGE_DEPTHSTENCIL,intz,D3DPOOL_DEFAULT,&texture,nullptr);
    if (FAILED(hr)) return hr;
    next.depth.texture.reset(texture);
    IDirect3DSurface9* surface = nullptr;
    if (FAILED(hr = texture->lpVtbl->GetSurfaceLevel(texture,0,&surface))) return hr;
    next.depth.surface.reset(surface);
    for (auto* target : {&next.coverage,&next.linear,&next.raw,&next.rim}) {
        if (coverageOnly && target!=&next.coverage) continue;
        const auto format = target == &next.linear ? D3DFMT_R32F :
            target==&next.raw ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
        if (FAILED(hr = create_texture_target(d,w,h,*target,format))) return hr;
    }
    targets = std::move(next);
    return S_OK;
}

HRESULT Lighting::render(IDirect3DDevice9* d, IDirect3DSurface9* color, IDirect3DSurface9* depth, AoView mode) {
    auto& states=geometry.states;
    auto* api = d->lpVtbl;
    D3DSURFACE_DESC desc{}, ds{};
    D3DVIEWPORT9 vp{};
    if (FAILED(color->lpVtbl->GetDesc(color,&desc)) || FAILED(depth->lpVtbl->GetDesc(depth,&ds)) ||
        desc.Format != D3DFMT_X8R8G8B8 || ds.Format != D3DFMT_D24S8 ||
        ds.Width != desc.Width || ds.Height != desc.Height || ds.MultiSampleType != desc.MultiSampleType ||
        FAILED(api->GetViewport(d,&vp))) return D3DERR_NOTAVAILABLE;
    IDirect3DSurface9* secondary = nullptr;
    if (SUCCEEDED(api->GetRenderTarget(d,1,&secondary)) && secondary) {
        secondary->lpVtbl->Release(secondary);
        return D3DERR_NOTAVAILABLE;
    }
    idle_frames = 0;
    const bool skipAmbient = mode==AoView::normals || mode==AoView::shadow || mode==AoView::bypass;
    const bool classify = mode==AoView::casters;
    const bool reflect=shadowSettings.ssr.debug || (shadowSettings.ssr.enabled &&
        (shadowSettings.ssr.strength>0 || shadowSettings.ssr.grazing>0) &&
        std::any_of(states.begin(),states.end(),[](auto& s){return s.reflection>0;}));
    const bool highlightOnly=mode==AoView::specular || (mode==AoView::bypass && !shadows && !reflect && !shadowSettings.lights.active());
    LightingFrame frame{d,color,depth,geometry,targets,shadowSettings,mode};
    const bool coverageOnly=skipAmbient && !reflect;
    const bool runGtao=!skipAmbient && !(reflect && mode==AoView::reflection);
    HRESULT hr;
    if (!highlightOnly) {
        if (FAILED(hr=surfaces.prepare(frame,classify,coverageOnly))) return hr;
        if (!classify) {
            if (FAILED(hr=prepareTargets(d,desc,coverageOnly))) return hr;
            if (runGtao && FAILED(hr=gtao.prepare(frame))) return hr;
        }
    }
    IDirect3DStateBlock9* block = nullptr;
    if (FAILED(hr = api->CreateStateBlock(d,D3DSBT_ALL,&block))) return hr;
    Com<IDirect3DStateBlock9> saved(block);
    const auto run = [&]() -> HRESULT {
        if (highlightOnly) return specular.render(frame);
        geometry.classify(shadowSettings.groups);
        if (classify) return surfaces.inspect(frame);

        bool mrt=false;
        HRESULT status=surfaces.render(frame,skipAmbient,mrt);
        if (FAILED(status) || mode==AoView::normals) return status;
        if (shadows) {
            shadow.report.result=shadow.render(frame,surfaces.covered.get(),desc.MultiSampleType!=D3DMULTISAMPLE_NONE);
            if (skipAmbient && mode!=AoView::bypass) return shadow.report.result;
        }
        if ((mode==AoView::normal || mode==AoView::bypass) && shadowSettings.specular.enabled) {
            if (FAILED(status=specular.render(frame))) return status;
        }
        if (shadowSettings.lights.active()) {
            status=local.render(frame);
            if (FAILED(status) || mode==AoView::lights) return status;
        }
        if (coverageOnly) return S_OK;
        const bool bounce=runGtao && gtao.resolveBounce(frame);
        if (mode==AoView::bounce && !bounce) return D3DERR_NOTAVAILABLE;
        if (FAILED(status=surfaces.linearDepth(frame))) return status;
        if (runGtao && FAILED(status=gtao.render(frame,mrt,bounce))) return status;
        return reflect ? reflections.render(frame) : status;
    };
    try { hr = run(); } catch (const std::bad_alloc&) { hr = E_OUTOFMEMORY; }
    api->SetRenderTarget(d,1,nullptr);
    for (DWORD i=0;i<(reflect ? 3u+ReflectionPass::hierarchyLevels : 4u);++i) api->SetTexture(d,i,nullptr);
    api->SetDepthStencilSurface(d,nullptr);
    for (auto restored : {api->SetRenderTarget(d,0,color),api->SetDepthStencilSurface(d,depth),
                          block->lpVtbl->Apply(block),api->SetViewport(d,&vp)})
        if (FAILED(restored)) hr = restored;
    return hr;
}
} // namespace lu
