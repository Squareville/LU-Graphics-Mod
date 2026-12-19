#include "lighting_passes.h"

namespace lu {
namespace {
#include "IntegrateBounce.h"
#include "DenoiseBounce.h"
#include "SurfaceBounce.h"
#include "ReconstructNormals.h"
#include "IntegrateHorizons.h"
#include "DenoiseVisibility.h"
#include "SurfaceAmbient.h"
}

HRESULT GtaoPass::prepare(const LightingFrame& frame) {
    auto* d=frame.device;
    const auto shader = [&](const BYTE* bytes, auto& out) {
        return out ? S_OK : create_pixel_shader(d,reinterpret_cast<const DWORD*>(bytes),out);
    };
    HRESULT hr;
    if (FAILED(hr=shader(ReconstructNormals,normals)) ||
        FAILED(hr=shader(IntegrateHorizons,horizons)) || FAILED(hr=shader(DenoiseVisibility,denoise)) ||
        FAILED(hr=shader(SurfaceAmbient,compose))) return hr;
    auto& visibility=frame.targets.visibility;
    if (visibility.surface) return S_OK;
    return create_texture_target(d,frame.geometry.width,frame.geometry.height,visibility,D3DFMT_A8R8G8B8);
}

bool GtaoPass::resolveBounce(const LightingFrame& frame) {
    auto* d=frame.device;
    const auto& selection=frame.selection;
    // Resolve the shaded, pre-AO scene once. Fall back to scalar visibility
    // if this device cannot allocate or sample the optional bounce path.
    const bool preview=selection.mode==RenderView::colorBleed;
    const auto ensure=[&](const BYTE* code,auto& shader) {
        return shader || SUCCEEDED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(code),shader));
    };
    return frame.settings.gtao.colorBleed>0 && (selection.mode==RenderView::normal || preview) &&
        ensure(IntegrateBounce,bounce) && ensure(DenoiseBounce,filterBounce) &&
        ensure(SurfaceBounce,surfaceBounce) &&
        SUCCEEDED(frame.resolveScene());
}

HRESULT GtaoPass::render(const LightingFrame& frame,bool mrt,bool useBounce) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    auto& visibility=t.visibility;
    const bool isolated=selection.mode==RenderView::gtaoOnly, preview=selection.mode==RenderView::colorBleed;
    const auto& projection=geometry.projection;
    const auto w=geometry.width, h=geometry.height;
    HRESULT status;
    const float params[]{projection._33,projection._43,1/projection._11,1/projection._22,
                         1.f/w,1.f/h,effects.gtao.radius,isolated ? 1.f : 0.f};
    IDirect3DTexture9* const inputs[]{t.coverage.texture.get(),t.scene.texture.get()};
    if (FAILED(status=draw_pixel_pass(d,visibility.surface.get(),w,h,normals.get(),t.linear.texture.get(),D3DTEXF_POINT,params)) ||
        FAILED(status = draw_pixel_pass(d,t.raw.surface.get(),w,h,useBounce ? bounce.get() : horizons.get(),t.linear.texture.get(),
                                        D3DTEXF_POINT,params,visibility.texture.get(),false,
                                        std::span(inputs).first(useBounce ? 2 : 1),useBounce))) return status;
    // Show the filtered visibility before strength, lighting, and bloom.
    if (isolated) return draw_pixel_pass(d,color,w,h,denoise.get(),t.linear.texture.get(),
                                         D3DTEXF_POINT,params,t.raw.texture.get());
    // The horizon pass has consumed the geometric normals. Reuse that
    // target for filtered visibility, leaving the second replay output intact.
    if (FAILED(status = draw_pixel_pass(d,visibility.surface.get(),w,h,useBounce ? filterBounce.get() : denoise.get(),
        t.linear.texture.get(),D3DTEXF_POINT,params,t.raw.texture.get(),false,{},useBounce))) return status;

    const float settings[]{effects.gtao.strength,selection.mode==RenderView::gtaoApplied ? 1.f : selection.mode==RenderView::coverage ? 2.f :
        selection.mode==RenderView::fresnel ? 3.f : 0.f,1.f/w,1.f/h, mrt ? 1.f : 0.f,preview ? 1.f : effects.gtao.colorBleed,0,0};
    IDirect3DTexture9* const extra[]{t.depth.texture.get(),t.rim.texture.get()};
    if (!preview) {
        status=draw_pixel_pass(d,color,w,h,compose.get(),visibility.texture.get(),
            D3DTEXF_POINT,settings,t.coverage.texture.get(),false,extra,false,nullptr,
            diagnostic(selection.mode) ? nullptr : depth);
        if (FAILED(status)) return status;
    }
    if (useBounce) status=draw_pixel_pass(d,color,w,h,surfaceBounce.get(),visibility.texture.get(),
        D3DTEXF_POINT,settings,t.coverage.texture.get(),!preview,extra,false,nullptr,
        depth,preview);
    return status;
}
} // namespace lu
