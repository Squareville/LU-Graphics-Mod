#include "lighting.h"
#include "hotkeys.h"
#include "IntegrateBounce.h"
#include "DenoiseBounce.h"
#include "SurfaceBounce.h"
#include <DirectXMath.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace lu {
namespace {
#include "AmbientHighlight.h"
#include "MappedHighlight.h"
#include "LinearizeDepth.h"
#include "ReconstructNormals.h"
#include "IntegrateHorizons.h"
#include "DenoiseVisibility.h"
#include "SurfaceAmbient.h"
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

HRESULT Lighting::prepare(IDirect3DDevice9* d, const D3DSURFACE_DESC& desc, bool onlyShadow) {
    auto& states=geometry.states;
    const auto shader = [&](const BYTE* bytes, auto& out) {
        return out ? S_OK : create_pixel_shader(d,reinterpret_cast<const DWORD*>(bytes),out);
    };
    HRESULT hr;
    if (FAILED(hr = shader(LinearizeDepth,linearize)) || FAILED(hr = shader(ReconstructNormals,normals)) ||
        FAILED(hr = shader(IntegrateHorizons,horizons)) || FAILED(hr = shader(DenoiseVisibility,denoise)) ||
        FAILED(hr = shader(SurfaceAmbient,compose)) ||
        FAILED(hr = shader(Covered,covered)) || FAILED(hr = shader(CoveredNormal,coveredNormal))) return hr;
    if (FAILED(hr=shader(CoveredVertex,coveredVertex)) || FAILED(hr=shader(CoveredUnlit,coveredUnlit)) ||
        FAILED(hr=shader(CoveredUnlitTexture,coveredUnlitTexture))) return hr;
    const BYTE* const programs[]{nullptr,RimBrick,RimVertex,RimTexture,RimTinted,RimDecal};
    static_assert(std::size(programs)==size_t(Rim::count));
    for (auto& state : states) {
        auto index=size_t(state.rim);
        if (index && FAILED(shader(programs[index],rimShaders[index]))) state.rim=Rim::none;
    }
    const UINT w = desc.Width, h = desc.Height;
    if (t.coverage.width==w && t.coverage.height==h && (onlyShadow || t.raw.surface)) return S_OK;
    t = {};
    Targets next;
    auto* api = d->lpVtbl;
    IDirect3DTexture9* texture = nullptr;
    constexpr auto intz = static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z'));
    hr = api->CreateTexture(d,w,h,1,D3DUSAGE_DEPTHSTENCIL,intz,D3DPOOL_DEFAULT,&texture,nullptr);
    if (FAILED(hr)) return hr;
    next.depth.texture.reset(texture);
    IDirect3DSurface9* surface = nullptr;
    if (FAILED(hr = texture->lpVtbl->GetSurfaceLevel(texture,0,&surface))) return hr;
    next.depth.surface.reset(surface);
    for (auto* target : {&next.coverage,&next.linear,&next.normals,&next.raw,&next.rim}) {
        if (onlyShadow && target!=&next.coverage) continue;
        const auto format = target == &next.linear ? D3DFMT_R32F :
            (target==&next.raw || target==&next.normals) ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
        if (FAILED(hr = create_texture_target(d,w,h,*target,format))) return hr;
    }
    t = std::move(next);
    return S_OK;
}

// Add only on the original opaque depth samples, after sunlight shadows and
// before GTAO. No extra render target or depth resolve is required.
HRESULT Lighting::addSpecular(IDirect3DDevice9* d,IDirect3DSurface9* color,IDirect3DSurface9* depth,bool debug) {
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const auto& width=geometry.width;
    const auto& height=geometry.height;
    auto* api=d->lpVtbl;
    const auto& settings=shadowSettings.specular;
    if (!debug && (!settings.enabled || !settings.strength)) return S_OK;
    if (!specularShader && FAILED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(AmbientHighlight),specularShader))) return E_FAIL;
    if (FAILED(api->SetDepthStencilSurface(d,nullptr)) || FAILED(api->SetRenderTarget(d,0,color)) ||
        FAILED(api->SetDepthStencilSurface(d,depth))) return E_FAIL;
    for (auto [k,v]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,0u},{D3DRS_STENCILENABLE,0u},
            {D3DRS_ALPHATESTENABLE,0u},{D3DRS_FOGENABLE,0u},{D3DRS_SRGBWRITEENABLE,0u},
            {D3DRS_SCISSORTESTENABLE,0u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_COLORWRITEENABLE,7u},
            {D3DRS_MULTISAMPLEANTIALIAS,1u},{D3DRS_MULTISAMPLEMASK,~0u},
            {D3DRS_ALPHABLENDENABLE,1u},{D3DRS_SEPARATEALPHABLENDENABLE,0u},
            {D3DRS_SRCBLEND,D3DBLEND_ONE},{D3DRS_DESTBLEND,D3DBLEND_ONE},{D3DRS_BLENDOP,D3DBLENDOP_ADD}})
        if (FAILED(api->SetRenderState(d,k,v))) return E_FAIL;
    if (debug && FAILED(api->Clear(d,0,nullptr,D3DCLEAR_TARGET,0,1,0))) return E_FAIL;
    const float axes[]{view._11,view._21,view._31,0,view._12,view._22,view._32,0,view._13,view._23,view._33,view._43};
    const float screen[]{1.f/width,1.f/height,1/projection._11,1/projection._22};
    if (FAILED(api->SetPixelShaderConstantF(d,1,axes,3)) || FAILED(api->SetPixelShaderConstantF(d,8,screen,1))) return E_FAIL;
    const ReplayState* prev=nullptr;
    for (size_t i=0;i<states.size();++i) {
        auto& s=states[i];
        if (!s.fill[3]) continue;
        const auto& draw=draws[i];
        const float* sun=s.vertex+4*s.material->light;
        float params[]{s.fog[0],s.fog[1],0,0,sun[0],sun[1],sun[2],settings.exponent,
                       s.fill[0]*settings.strength,s.fill[1]*settings.strength,s.fill[2]*settings.strength,0};
        s.rim=Rim::none;
        s.shader=specularShader.get();
        if (s.specularMap) {
            if (!mappedHighlight && FAILED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(MappedHighlight),mappedHighlight)))
                return E_FAIL;
            s.shader=mappedHighlight.get();
            if (FAILED(s.bindGloss(d,prev))) return E_FAIL;
        }
        s.control[3]=s.material->emission==Emission::vertex ? 1.f : 0.f;
        s.values[std::size(ReplayState::keys)-1]=D3DCMP_EQUAL;
        if (FAILED(s.apply(d,prev)) || FAILED(api->SetPixelShaderConstantF(d,5,params,3)) ||
            FAILED(api->DrawIndexedPrimitive(d,draw.type,draw.base,draw.min_vertex,draw.vertex_count,draw.start_index,draw.primitives))) return E_FAIL;
        prev=&s;
    }
    return S_OK;
}

HRESULT Lighting::render(IDirect3DDevice9* d, IDirect3DSurface9* color, IDirect3DSurface9* depth, AoView mode) {
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const bool isolated = mode == AoView::isolated;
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
    const bool onlyShadow = mode==AoView::normals || mode==AoView::shadow || mode==AoView::bypass;
    const bool classify = mode==AoView::casters;
    if (!coveredCutout && std::any_of(states.begin(),states.end(),[](auto& s){return s.cutout;})) {
        auto result=create_pixel_shader(d,reinterpret_cast<const DWORD*>(CoveredCutout),coveredCutout);
        if (FAILED(result)) return result;
    }
    const bool reflect=shadowSettings.ssr.debug || (shadowSettings.ssr.enabled &&
        (shadowSettings.ssr.strength>0 || shadowSettings.ssr.grazing>0) &&
        std::any_of(states.begin(),states.end(),[](auto& s){return s.reflection>0;}));
    bool highlightOnly=mode==AoView::specular || (mode==AoView::bypass && !shadows && !reflect && !shadowSettings.lights.active());
    auto hr = highlightOnly ? S_OK : classify ? (casterDebug ? S_OK :
        create_pixel_shader(d,reinterpret_cast<const DWORD*>(CasterDebug),casterDebug)) : prepare(d,desc,onlyShadow && !reflect);
    if (FAILED(hr)) return hr;
    IDirect3DStateBlock9* block = nullptr;
    if (FAILED(hr = api->CreateStateBlock(d,D3DSBT_ALL,&block))) return hr;
    Com<IDirect3DStateBlock9> saved(block);
    const auto w = desc.Width, h = desc.Height;
    const auto run = [&]() -> HRESULT {
        HRESULT status;
        if (highlightOnly) return addSpecular(d,color,depth,mode==AoView::specular);
        geometry.classify(shadowSettings.groups);
        if (classify) {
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
            const bool pick=inspectorPressed(shadowSettings.inspectorHotkey,pickDown);
            D3DDEVICE_CREATION_PARAMETERS cp{};
            RECT area{};
            POINT pt{};
            if (pick && SUCCEEDED(api->GetCreationParameters(d,&cp)) && cp.hFocusWindow==GetForegroundWindow() &&
                GetCursorPos(&pt) && ScreenToClient(cp.hFocusWindow,&pt) &&
                GetClientRect(cp.hFocusWindow,&area) && PtInRect(&area,pt)) {
                pt.x=LONG(uint64_t(pt.x)*w/area.right);
                pt.y=LONG(uint64_t(pt.y)*h/area.bottom);
                if (SUCCEEDED(replay(true))) inspectPixel(geometry,d,color,pt,shadowSettings.lights.catalog);
            }
            return replay(false);
        }
        const float axes[]{view._11,view._21,view._31,0, view._12,view._22,view._32,0, view._13,view._23,view._33,view._43};
        if (FAILED(status=api->SetDepthStencilSurface(d,nullptr)) ||
            FAILED(status=api->SetRenderTarget(d,0,t.coverage.surface.get())) ||
            FAILED(status=api->SetDepthStencilSurface(d,t.depth.surface.get())) ||
            FAILED(status=api->SetPixelShaderConstantF(d,1,axes,3))) return status;
        for (auto [key,value] : {std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,1u},
             {D3DRS_ALPHATESTENABLE,0u},{D3DRS_FOGENABLE,0u},{D3DRS_ALPHABLENDENABLE,0u},
             {D3DRS_STENCILENABLE,0u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_MULTISAMPLEMASK,~0u}})
            if (FAILED(status=api->SetRenderState(d,key,value))) return status;
        const bool mrt = !onlyShadow && !isolated && mode!=AoView::coverage && mode!=AoView::applied &&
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
        if (mode==AoView::normals) {
            if (!normalDebug && FAILED(status=create_pixel_shader(d,
                reinterpret_cast<const DWORD*>(ShadowNormals),normalDebug))) return status;
            return draw_pixel_pass(d,color,w,h,normalDebug.get(),t.coverage.texture.get(),D3DTEXF_POINT);
        }
        if (shadows) {
            auto result=projectShadows(d,color,depth,mode==AoView::shadow,desc.MultiSampleType!=D3DMULTISAMPLE_NONE);
            report.result=result;
            if (onlyShadow && mode!=AoView::bypass) return result;
        }
        if ((mode==AoView::normal || mode==AoView::bypass) && shadowSettings.specular.enabled) {
            status=addSpecular(d,color,depth,false);
            if (FAILED(status)) return status;
        }
        if (shadowSettings.lights.active()) {
            status=addLocalLights(d,color,depth);
            if (FAILED(status) || mode==AoView::lights) return status;
        }
        if (onlyShadow && !reflect) return S_OK;
        const float params[]{projection._33,projection._43,1/projection._11,1/projection._22,
                             1.f/w,1.f/h,1.3f,isolated ? 1.f : 0.f};
        auto pass = [&](TextureTarget& dest, auto& shader, TextureTarget& input, IDirect3DTexture9* aux = nullptr) {
            return draw_pixel_pass(d,dest.surface.get(),w,h,shader.get(),input.texture.get(),D3DTEXF_POINT,params,aux);
        };
        if (reflect && (onlyShadow || mode==AoView::reflection))
            return FAILED(status=pass(t.linear,linearize,t.depth)) ? status : reflectScene(d,color,depth);
        // Resolve the shaded, pre-AO scene once. Fall back to scalar visibility
        // if this device cannot allocate or sample the optional bounce path.
        const bool preview=mode==AoView::bounce;
        const auto ensure=[&](const BYTE* code,auto& shader) {
            return shader || SUCCEEDED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(code),shader));
        };
        const bool useBounce=bleed>0 && (mode==AoView::normal || preview) &&
            ensure(IntegrateBounce,bounce) && ensure(DenoiseBounce,filterBounce) &&
            ensure(SurfaceBounce,surfaceBounce) &&
            (t.scene.surface || SUCCEEDED(create_texture_target(d,w,h,t.scene,desc.Format))) &&
            SUCCEEDED(api->StretchRect(d,color,nullptr,t.scene.surface.get(),nullptr,D3DTEXF_NONE));
        if (preview && !useBounce) return D3DERR_NOTAVAILABLE;
        IDirect3DTexture9* const inputs[]{t.coverage.texture.get(),t.scene.texture.get()};
        if (FAILED(status = pass(t.linear,linearize,t.depth)) ||
            FAILED(status = pass(t.normals,normals,t.linear)) ||
            FAILED(status = draw_pixel_pass(d,t.raw.surface.get(),w,h,useBounce ? bounce.get() : horizons.get(),t.linear.texture.get(),
                                            D3DTEXF_POINT,params,t.normals.texture.get(),false,
                                            std::span(inputs).first(useBounce ? 2 : 1),useBounce))) return status;
        // Show the filtered visibility before strength, lighting, and bloom.
        if (isolated) return draw_pixel_pass(d,color,w,h,denoise.get(),t.linear.texture.get(),
                                             D3DTEXF_POINT,params,t.raw.texture.get());
        // The horizon pass has consumed the geometric normals. Reuse that
        // target for filtered visibility, leaving the second replay output intact.
        if (FAILED(status = draw_pixel_pass(d,t.normals.surface.get(),w,h,useBounce ? filterBounce.get() : denoise.get(),
            t.linear.texture.get(),D3DTEXF_POINT,params,t.raw.texture.get(),false,{},useBounce))) return status;

        const float settings[]{aoStrength,mode==AoView::applied ? 1.f : mode==AoView::coverage ? 2.f :
            mode==AoView::fresnel ? 3.f : 0.f,1.f/w,1.f/h, mrt ? 1.f : 0.f,preview ? 1.f : bleed,0,0};
        IDirect3DTexture9* const extra[]{t.depth.texture.get(),t.rim.texture.get()};
        if (!preview) {
            status=draw_pixel_pass(d,color,w,h,compose.get(),t.normals.texture.get(),
                D3DTEXF_POINT,settings,t.coverage.texture.get(),false,extra,false,nullptr,
                diagnostic(mode) ? nullptr : depth);
            if (FAILED(status)) return status;
        }
        if (useBounce) status=draw_pixel_pass(d,color,w,h,surfaceBounce.get(),t.normals.texture.get(),
            D3DTEXF_POINT,settings,t.coverage.texture.get(),!preview,extra,false,nullptr,
            depth,preview);
        return SUCCEEDED(status) && reflect ? reflectScene(d,color,depth) : status;
    };
    try { hr = run(); } catch (const std::bad_alloc&) { hr = E_OUTOFMEMORY; }
    api->SetRenderTarget(d,1,nullptr);
    for (DWORD i=0;i<(reflect ? 3u+t.hierarchy.size() : 4u);++i) api->SetTexture(d,i,nullptr);
    api->SetDepthStencilSurface(d,nullptr);
    for (auto restored : {api->SetRenderTarget(d,0,color),api->SetDepthStencilSurface(d,depth),
                          block->lpVtbl->Apply(block),api->SetViewport(d,&vp)})
        if (FAILED(restored)) hr = restored;
    return hr;
}
} // namespace lu
