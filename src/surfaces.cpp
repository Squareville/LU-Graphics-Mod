#include "lighting_passes.h"
#include "hotkeys.h"
#include <algorithm>

namespace lu {
namespace {
#include "LinearizeDepth.h"
#include "Covered.h"
#include "CoveredUnlit.h"
#include "CoveredUnlitTexture.h"
#include "CoveredCutout.h"
#include "CasterDebug.h"
#include "ShadowNormals.h"
#include "CoveredNormal.h"
#include "CoveredVertex.h"
#include "RimBrick.h"
#include "RimVertex.h"
#include "RimTexture.h"
#include "RimTinted.h"
#include "RimDecal.h"

} // namespace

HRESULT SurfacePass::prepare(const LightingFrame& frame,bool classify,bool coverageOnly) {
    auto* d=frame.device;
    auto& states=frame.geometry.states;
    const auto shader = [&](const BYTE* bytes, auto& out) {
        return out ? S_OK : create_pixel_shader(d,reinterpret_cast<const DWORD*>(bytes),out);
    };
    HRESULT hr;
    if (!coveredCutout && std::any_of(states.begin(),states.end(),[](auto& s){return s.cutout;}) &&
        FAILED(hr=shader(CoveredCutout,coveredCutout))) return hr;
    if (classify) return shader(CasterDebug,casterDebug);
    if (!coverageOnly && FAILED(hr=shader(LinearizeDepth,linearize))) return hr;
    if (FAILED(hr = shader(Covered,covered)) || FAILED(hr = shader(CoveredNormal,coveredNormal))) return hr;
    if (FAILED(hr=shader(CoveredVertex,coveredVertex)) || FAILED(hr=shader(CoveredUnlit,coveredUnlit)) ||
        FAILED(hr=shader(CoveredUnlitTexture,coveredUnlitTexture))) return hr;
    const BYTE* const programs[]{nullptr,RimBrick,RimVertex,RimTexture,RimTinted,RimDecal};
    static_assert(std::size(programs)==size_t(Rim::count));
    for (auto& state : states) {
        auto index=size_t(state.rim);
        if (index && FAILED(shader(programs[index],rimShaders[index]))) state.rim=Rim::none;
    }
    return S_OK;
}

HRESULT SurfacePass::inspect(const LightingFrame& frame) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    auto* api=d->lpVtbl;
    const auto w=geometry.width, h=geometry.height;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    HRESULT status;
    // Test against the game's own depth including excluded foreground objects.
    // Preserve multisample coverage and leave all scene depth samples intact.
    for (auto [key,value] : {std::pair{D3DRS_ZENABLE,1u},{D3DRS_ALPHATESTENABLE,0u},
         {D3DRS_FOGENABLE,0u},{D3DRS_ALPHABLENDENABLE,0u},{D3DRS_STENCILENABLE,0u},
         {D3DRS_MULTISAMPLEANTIALIAS,1u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_MULTISAMPLEMASK,~0u}})
        if (FAILED(status=api->SetRenderState(d,key,value))) return status;
    TextureTarget target;
    color->lpVtbl->AddRef(color);
    target.surface.reset(color);
    auto replay=[&](bool picking) {
        return draw_depth_equal_replay(d,target,draws,[&](size_t i) {
            auto& state=states[i];
            const auto& m=*state.material;
            state.shader=state.cutout ? coveredCutout.get() : casterDebug.get();
            state.rim=Rim::none;
            state.values[std::size(ReplayState::keys)-1]=D3DCMP_EQUAL;
            if (picking) {
                unsigned id=unsigned(i)+1;
                state.control[0]=float(pickCheck(id))/255.f;
                state.control[1]=float(id>>8)/255.f;
                state.control[2]=float(id&255)/255.f;
            } else {
                state.control[0]=state.selected && state.equipment ? 1.f : 0.f;
                state.control[1]=state.selected ? 1.f : 0.f;
                state.control[2]=!state.selected && (m.receiver || state.cutout) ? 1.f : 0.f;
            }
            return state.apply(d,i ? &states[i-1] : nullptr);
        });
    };
    const bool pick=inspectorPressed(effects.shadows.inspectorHotkey,pickDown);
    D3DDEVICE_CREATION_PARAMETERS cp{};
    RECT area{};
    POINT pt{};
    if (pick && SUCCEEDED(api->GetCreationParameters(d,&cp)) && cp.hFocusWindow==GetForegroundWindow() &&
        GetCursorPos(&pt) && ScreenToClient(cp.hFocusWindow,&pt) &&
        GetClientRect(cp.hFocusWindow,&area) && PtInRect(&area,pt)) {
        pt.x=LONG(uint64_t(pt.x)*w/area.right);
        pt.y=LONG(uint64_t(pt.y)*h/area.bottom);
        if (SUCCEEDED(replay(true))) inspectPixel(geometry,d,color,pt,effects.lights.catalog);
    }
    return replay(false);
}

HRESULT SurfacePass::render(const LightingFrame& frame,bool skipAmbient,bool& mrt) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    auto* api=d->lpVtbl;
    const auto w=geometry.width, h=geometry.height;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    HRESULT status;
    const auto& view=geometry.view;
    const bool isolated=selection.mode==RenderView::gtaoOnly;
    const float axes[]{view._11,view._21,view._31,0, view._12,view._22,view._32,0, view._13,view._23,view._33,view._43};
    if (FAILED(status=api->SetDepthStencilSurface(d,nullptr)) ||
        FAILED(status=api->SetRenderTarget(d,0,t.coverage.surface.get())) ||
        FAILED(status=api->SetDepthStencilSurface(d,t.depth.surface.get())) ||
        FAILED(status=api->SetPixelShaderConstantF(d,1,axes,3))) return status;
    for (auto [key,value] : {std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,1u},
         {D3DRS_ALPHATESTENABLE,0u},{D3DRS_FOGENABLE,0u},{D3DRS_ALPHABLENDENABLE,0u},
         {D3DRS_STENCILENABLE,0u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_MULTISAMPLEMASK,~0u}})
        if (FAILED(status=api->SetRenderState(d,key,value))) return status;
    mrt = !skipAmbient && !isolated && selection.mode!=RenderView::coverage && selection.mode!=RenderView::gtaoApplied &&
        SUCCEEDED(api->SetRenderTarget(d,1,t.rim.surface.get()));
    if (mrt && FAILED(api->SetRenderState(d,D3DRS_COLORWRITEENABLE1,7))) return E_FAIL;
    status=draw_depth_equal_replay(d,t.coverage,draws,[&](size_t i) {
        auto& state=states[i];
        const auto& m=*state.material;
        if (!mrt) state.rim=Rim::none;
        state.shader = state.cutout ? coveredCutout.get() : state.rim!=Rim::none ? rimShaders[size_t(state.rim)].get() :
                       m.emission==Emission::unlitTexture ? coveredUnlitTexture.get() :
                       m.emission==Emission::unlitColor ? coveredUnlit.get() :
                       m.emission==Emission::vertex ? coveredVertex.get() :
                       m.world_normal ? coveredNormal.get() : covered.get();
        return state.apply(d,i ? &states[i-1] : nullptr);
    },true);
    if (mrt && FAILED(api->SetRenderTarget(d,1,nullptr))) return E_FAIL;
    if (FAILED(status)) return status;
    if (selection.mode==RenderView::normals) {
        if (!normalDebug && FAILED(status=create_pixel_shader(d,
            reinterpret_cast<const DWORD*>(ShadowNormals),normalDebug))) return status;
        return draw_pixel_pass(d,color,w,h,normalDebug.get(),t.coverage.texture.get(),D3DTEXF_POINT);
    }
    return S_OK;
}

HRESULT SurfacePass::linearDepth(const LightingFrame& frame) {
    const auto& p=frame.geometry.projection;
    const float params[]{p._33,p._43,1/p._11,1/p._22};
    auto& t=frame.targets;
    return draw_pixel_pass(frame.device,t.linear.surface.get(),frame.geometry.width,frame.geometry.height,
        linearize.get(),t.depth.texture.get(),D3DTEXF_POINT,params);
}
} // namespace lu
