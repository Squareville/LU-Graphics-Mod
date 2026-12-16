#include "lighting_passes.h"

namespace lu {
namespace {
#include "AmbientHighlight.h"
#include "MappedHighlight.h"
}

// Add only on the original opaque depth samples, after sunlight shadows and
// before GTAO. No extra render target or depth resolve is required.
HRESULT SpecularPass::render(const LightingFrame& frame) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    const bool debug=selection.mode==RenderView::specular;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const auto& width=geometry.width;
    const auto& height=geometry.height;
    auto* api=d->lpVtbl;
    const auto& settings=effects.specular;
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

} // namespace lu
