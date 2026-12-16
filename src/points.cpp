#include "gtao.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lu {
namespace {
#include "PointPlain.h"
#include "PointPlastic.h"
#include "PointMapped.h"
#include "PointBrick.h"
#include "PointVertex.h"
#include "PointTexture.h"
#include "PointTinted.h"
#include "PointDecal.h"
#include "PointDual.h"
#include "PointMetal2.h"
#include "PointMetal3.h"
#include "PointMetal4.h"
const BYTE* const programs[]{PointPlain,PointPlastic,PointMapped,PointBrick,PointVertex,PointTexture,
    PointTinted,PointDecal,PointDual,PointMetal2,PointMetal3,PointMetal4};
unsigned variant(const AoState& s) {
    auto& m=*s.material;
    if (m.metal!=Metal::none) return 8+unsigned(m.metal);
    if (m.plastic==PlasticReplay::dualUV) return 8;
    if (s.specularMap) return 2;
    if (s.rim!=Rim::none) return 2+unsigned(s.rim);
    return m.world_normal || m.plastic==PlasticReplay::plain ? 1 : 0;
}
struct LineVertex { float x,y,z,w; DWORD color; };
HRESULT guides(IDirect3DDevice9* d,const std::vector<PointLight>& lights,const D3DMATRIX& proj,UINT width,UINT height) {
    auto api=d->lpVtbl;
    std::vector<LineVertex> lines;
    for (auto& l:lights) {
        auto screen=[&](XYZ p) {
            return LineVertex{(1+proj._11*p[0]/p[2])*width*.5f,(1-proj._22*p[1]/p[2])*height*.5f,0,1,
                D3DCOLOR_XRGB(int(l.color[0]*255),int(l.color[1]*255),int(l.color[2]*255))};
        };
        for (int axis=0;axis<3;++axis) {
            XYZ prev{};
            for (int i=0;i<=64;++i) {
                float angle=i*std::numbers::pi_v<float>/32;
                auto p=l.position;
                p[axis]+=l.range*std::cos(angle);
                p[(axis+1)%3]+=l.range*std::sin(angle);
                if (i && p[2]>0 && prev[2]>0) {
                    lines.push_back(screen(prev));
                    lines.push_back(screen(p));
                }
                prev=p;
            }
        }
        if (l.position[2]>0) {
            auto v=screen(l.position);
            v.color=0xffffffff;
            for (float delta:{-8.f,8.f}) { auto a=v; a.x+=delta; lines.push_back(a); }
            for (float delta:{-8.f,8.f}) { auto a=v; a.y+=delta; lines.push_back(a); }
        }
    }
    if (lines.empty()) return S_OK;
    if (FAILED(api->SetPixelShader(d,nullptr)) || FAILED(api->SetVertexShader(d,nullptr)) ||
        FAILED(api->SetFVF(d,D3DFVF_XYZRHW|D3DFVF_DIFFUSE)) ||
        FAILED(api->SetRenderState(d,D3DRS_ZENABLE,FALSE)) ||
        FAILED(api->SetRenderState(d,D3DRS_ALPHABLENDENABLE,FALSE)) ||
        FAILED(api->SetRenderState(d,D3DRS_SCISSORTESTENABLE,FALSE)) ||
        FAILED(api->SetTextureStageState(d,0,D3DTSS_COLOROP,D3DTOP_SELECTARG1)) ||
        FAILED(api->SetTextureStageState(d,0,D3DTSS_COLORARG1,D3DTA_DIFFUSE)) ||
        FAILED(api->SetTextureStageState(d,1,D3DTSS_COLOROP,D3DTOP_DISABLE))) return E_FAIL;
    return api->DrawPrimitiveUP(d,D3DPT_LINELIST,UINT(lines.size()/2),lines.data(),sizeof(LineVertex));
}
}
HRESULT Gtao::addPoints(IDirect3DDevice9* d,IDirect3DSurface9* color,IDirect3DSurface9* depth) {
    auto& cfg=shadowSettings.points;
    auto api=d->lpVtbl;
    if (!cfg.catalog) return S_OK;
    auto lights=cfg.catalog->resolve(transformProvider());
    for (auto& light:lights) {
        auto [x,y,z]=light.position;
        light.position={x*view._11+y*view._21+z*view._31+view._41,
                        x*view._12+y*view._22+z*view._32+view._42,
                        x*view._13+y*view._23+z*view._33+view._43};
        light.intensity*=light.cameraFade(light.position);
    }
    std::erase_if(lights,[&](const auto& light) {
        if (light.intensity<=0) return true;
        auto [x,y,z]=light.position;
        float r=light.range;
        return z+r<=0 || std::abs(x*projection._11)>z+r*std::hypot(1.f,projection._11)
            || std::abs(y*projection._22)>z+r*std::hypot(1.f,projection._22);
    });
    if (lights.empty() && !cfg.debug) return S_OK;
    if (FAILED(api->SetDepthStencilSurface(d,nullptr)) || FAILED(api->SetRenderTarget(d,0,color)) ||
        FAILED(api->SetDepthStencilSurface(d,depth))) return E_FAIL;
    for (auto [k,v]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,0u},{D3DRS_STENCILENABLE,0u},
        {D3DRS_ALPHATESTENABLE,0u},{D3DRS_FOGENABLE,0u},{D3DRS_SRGBWRITEENABLE,0u},
        {D3DRS_SCISSORTESTENABLE,0u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_COLORWRITEENABLE,7u},
        {D3DRS_MULTISAMPLEANTIALIAS,1u},{D3DRS_MULTISAMPLEMASK,~0u},
        {D3DRS_ALPHABLENDENABLE,1u},{D3DRS_SEPARATEALPHABLENDENABLE,0u},
        {D3DRS_SRCBLEND,D3DBLEND_ONE},{D3DRS_DESTBLEND,D3DBLEND_ONE},{D3DRS_BLENDOP,D3DBLENDOP_ADD}})
        if (FAILED(api->SetRenderState(d,k,v))) return E_FAIL;
    if (cfg.debug==1) return guides(d,lights,projection,width,height);
    if (!t.scene.surface && FAILED(create_texture_target(d,width,height,t.scene))) return E_FAIL;
    if (FAILED(api->StretchRect(d,color,nullptr,t.scene.surface.get(),nullptr,D3DTEXF_NONE))) return E_FAIL;
    if (cfg.debug && FAILED(api->Clear(d,0,nullptr,D3DCLEAR_TARGET,0,1,0))) return E_FAIL;
    for (DWORD slot:{2u,3u}) {
        if (FAILED(api->SetTexture(d,slot,reinterpret_cast<IDirect3DBaseTexture9*>(slot==2 ? t.depth.texture.get() : t.scene.texture.get())))) return E_FAIL;
        for (auto [k,v]:{std::pair{D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP},{D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP}})
            if (FAILED(api->SetSamplerState(d,slot,k,v))) return E_FAIL;
        if (FAILED(api->SetSamplerState(d,slot,D3DSAMP_MINFILTER,D3DTEXF_POINT)) ||
            FAILED(api->SetSamplerState(d,slot,D3DSAMP_MAGFILTER,D3DTEXF_POINT)) ||
            FAILED(api->SetSamplerState(d,slot,D3DSAMP_MIPFILTER,D3DTEXF_NONE)) ||
            FAILED(api->SetSamplerState(d,slot,D3DSAMP_SRGBTEXTURE,FALSE))) return E_FAIL;
    }
    const float axes[]{view._11,view._21,view._31,view._41,view._12,view._22,view._32,view._42,
                       view._13,view._23,view._33,view._43};
    const float screen[]{1.f/width,1.f/height,1/projection._11,1/projection._22,
                         projection._33,projection._43,float(cfg.debug),0};
    if (FAILED(api->SetPixelShaderConstantF(d,1,axes,3)) || FAILED(api->SetPixelShaderConstantF(d,8,screen,2))) return E_FAIL;
    for (auto& light:lights) {
        auto [x,y,z]=light.position;
        auto [r,g,b]=light.color;
        float gain=light.intensity;
        float data[]{x,y,z,1/(light.range*light.range),r*gain,g*gain,b*gain,light.radius*light.radius};
        if (FAILED(api->SetPixelShaderConstantF(d,6,data,2))) return E_FAIL;
        const AoState* prev=nullptr;
        for (size_t i=0;i<states.size();++i) {
            auto& s=states[i];
            auto& m=*s.material;
            // Some Basic pairs have no light register and no emission annotation.
            bool unlit=m.light<0 || m.emission==Emission::unlitColor || m.emission==Emission::unlitTexture;
            if (unlit && !light.unlit) continue;
            s.rim=s.pointRim;
            auto index=variant(s);
            auto& shader=pointShaders[index];
            if (!shader && FAILED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(programs[index]),shader))) return E_FAIL;
            s.shader=shader.get();
            s.values[std::size(AoState::keys)-1]=D3DCMP_EQUAL;
            float spec=m.metal==Metal::none ? s.pointGloss : 1.f;
            // Match the default plastic highlight without coupling lights to ambient tuning.
            float material[]{s.fog[0],s.fog[1],spec,SpecularSettings{}.exponent};
            auto& draw=draws[i];
            if (FAILED(s.apply(d,prev)) || FAILED(s.bindGloss(d,prev)) ||
                FAILED(api->SetPixelShaderConstantF(d,5,material,1)) ||
                FAILED(api->DrawIndexedPrimitive(d,draw.type,draw.base,draw.min_vertex,draw.vertex_count,draw.start_index,draw.primitives))) return E_FAIL;
            prev=&s;
        }
    }
    api->SetTexture(d,2,nullptr);
    api->SetTexture(d,3,nullptr);
    return S_OK;
}
} // namespace lu
