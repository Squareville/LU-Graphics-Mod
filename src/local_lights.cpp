#include "lighting_passes.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lu {
namespace {
#include "LightPlain.h"
#include "LightPlastic.h"
#include "LightMapped.h"
#include "LightBrick.h"
#include "LightVertex.h"
#include "LightTexture.h"
#include "LightTinted.h"
#include "LightDecal.h"
#include "LightDual.h"
#include "LightMetal2.h"
#include "LightMetal3.h"
#include "LightMetal4.h"
const BYTE* const punctualPrograms[]{LightPlain,LightPlastic,LightMapped,LightBrick,LightVertex,LightTexture,
    LightTinted,LightDecal,LightDual,LightMetal2,LightMetal3,LightMetal4};
#include "AreaLightPlain.h"
#include "AreaLightPlastic.h"
#include "AreaLightMapped.h"
#include "AreaLightBrick.h"
#include "AreaLightVertex.h"
#include "AreaLightTexture.h"
#include "AreaLightTinted.h"
#include "AreaLightDecal.h"
#include "AreaLightDual.h"
#include "AreaLightMetal2.h"
#include "AreaLightMetal3.h"
#include "AreaLightMetal4.h"
const BYTE* const areaPrograms[]{AreaLightPlain,AreaLightPlastic,AreaLightMapped,AreaLightBrick,AreaLightVertex,AreaLightTexture,
    AreaLightTinted,AreaLightDecal,AreaLightDual,AreaLightMetal2,AreaLightMetal3,AreaLightMetal4};
constexpr BYTE matrixData[]{
#include "ltc_1.inc"
};
constexpr BYTE magnitudeData[]{
#include "ltc_2.inc"
};
static_assert(sizeof(matrixData)==64*64*8 && sizeof(magnitudeData)==sizeof(matrixData));
HRESULT bindTable(IDirect3DDevice9* d,Com<IDirect3DTexture9>& table,DWORD slot,const BYTE* data) {
    auto api=d->lpVtbl;
    if (!table) {
        IDirect3DTexture9* raw=nullptr;
        if (FAILED(api->CreateTexture(d,64,64,1,D3DUSAGE_DYNAMIC,D3DFMT_A16B16G16R16F,D3DPOOL_DEFAULT,&raw,nullptr)))
            return E_FAIL;
        Com<IDirect3DTexture9> texture(raw);
        D3DLOCKED_RECT lock{};
        if (FAILED(raw->lpVtbl->LockRect(raw,0,&lock,nullptr,D3DLOCK_DISCARD))) return E_FAIL;
        for (int y=0;y<64;++y)
            memcpy(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch,data+y*512,512);
        if (FAILED(raw->lpVtbl->UnlockRect(raw,0))) return E_FAIL;
        table=std::move(texture);
    }
    if (FAILED(api->SetTexture(d,slot,reinterpret_cast<IDirect3DBaseTexture9*>(table.get())))) return E_FAIL;
    for (auto [key,value]:{std::pair{D3DSAMP_ADDRESSU,DWORD(D3DTADDRESS_CLAMP)},
        {D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP},{D3DSAMP_MAGFILTER,D3DTEXF_LINEAR},
        {D3DSAMP_MINFILTER,D3DTEXF_LINEAR},{D3DSAMP_MIPFILTER,D3DTEXF_NONE},{D3DSAMP_SRGBTEXTURE,0}})
        if (FAILED(api->SetSamplerState(d,slot,key,value))) return E_FAIL;
    return S_OK;
}
unsigned variant(const ReplayState& s) {
    auto& m=*s.material;
    if (m.metal!=Metal::none) return 8+unsigned(m.metal);
    if (m.plastic==PlasticReplay::dualUV) return 8;
    if (s.specularMap) return 2;
    if (s.rim!=Rim::none) return 2+unsigned(s.rim);
    return m.world_normal || m.plastic==PlasticReplay::plain ? 1 : 0;
}
// Test each inward-facing frustum plane against the furthest point
// of the spherical sector along that plane normal.
bool outside(const LocalLight& l,const D3DMATRIX& p) {
    auto [x,y,z]=l.position;
    auto [dx,dy,dz]=l.direction;
    if (z+l.extent(dz)<-p._43/p._33) return true;
    if (p._33>1 && z-l.extent(-dz)>-p._43/(p._33-1)) return true;
    auto side=[&](float a,float pos,float dir) {
        float length=std::hypot(a,1.f);
        return a*pos+z+length*l.extent((a*dir+dz)/length)<0;
    };
    return side(p._11,x,dx) || side(-p._11,x,dx) || side(p._22,y,dy) || side(-p._22,y,dy);
}
RECT bounds(const LocalLight& l,const D3DMATRIX& p,UINT width,UINT height) {
    auto [x,y,z]=l.position;
    auto [dx,dy,dz]=l.direction;
    // Project a conservative view-space box, including sectors crossing the eye.
    float nearZ=std::max(-p._43/p._33,z-l.extent(-dz));
    float farZ=std::max(nearZ,z+l.extent(dz));
    auto edge=[&](float a,float scale,UINT pixels,bool high) {
        float ndc=a*scale/((a>0)==high ? nearZ : farZ);
        float pixel=(1+std::clamp(ndc,-1.f,1.f))*.5f*pixels;
        return high ? std::min(LONG(pixels),LONG(std::ceil(pixel))+1) : std::max(0L,LONG(pixel)-1);
    };
    return {edge(x-l.extent(-dx),p._11,width,false),edge(-y-l.extent(dy),p._22,height,false),
            edge(x+l.extent(dx),p._11,width,true),edge(-y+l.extent(-dy),p._22,height,true)};
}
XYZ cross(XYZ a,XYZ b) {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
struct LineVertex { float x,y,z,w; DWORD color; };
HRESULT guides(IDirect3DDevice9* d,const std::vector<LocalLight>& lights,const D3DMATRIX& proj,UINT width,UINT height) {
    auto api=d->lpVtbl;
    std::vector<LineVertex> lines;
    for (auto& l:lights) {
        auto screen=[&](XYZ p) {
            return LineVertex{(1+proj._11*p[0]/p[2])*width*.5f,(1-proj._22*p[1]/p[2])*height*.5f,0,1,
                D3DCOLOR_XRGB(int(l.color[0]*255),int(l.color[1]*255),int(l.color[2]*255))};
        };
        if (l.type!=LightType::point) {
            XYZ n=l.direction;
            auto u=cross(n,std::abs(n[1])<.9f ? XYZ{0,1,0} : XYZ{1,0,0});
            float len=std::hypot(u[0],u[1],u[2]);
            for (auto& f:u) f/=len;
            if (l.type==LightType::area) u=cross(l.up,n);
            auto v=cross(n,u);
            auto point=[&](float axial,float a,float b) {
                XYZ r=l.position;
                for (int k=0;k<3;++k) r[k]+=l.range*(axial*n[k]+a*u[k]+b*v[k]);
                return r;
            };
            auto line=[&](XYZ a,XYZ b,bool white) {
                float nearZ=-proj._43/proj._33;
                if (a[2]<nearZ && b[2]<nearZ) return;
                if (a[2]>b[2]) std::swap(a,b);
                if (a[2]<nearZ) {
                    float t=(nearZ-a[2])/(b[2]-a[2]);
                    for (int j=0;j<3;++j) a[j]+=t*(b[j]-a[j]);
                }
                for (auto pos:{a,b}) {
                    auto vertex=screen(pos);
                    if (white) vertex.color=0xffffffff;
                    lines.push_back(vertex);
                }
            };
            if (l.type==LightType::area) {
                float w=.5f*l.width/l.range,h=.5f*l.height/l.range;
                for (float side:{-1.f,1.f}) {
                    line(point(0,-w,side*h),point(0,w,side*h),false);
                    line(point(0,side*w,-h),point(0,side*w,h),false);
                }
            } else for (float c:{l.outerCos,l.innerCos}) {
                float radius=std::sqrt(1-c*c);
                XYZ prev{};
                for (int i=0;i<=64;++i) {
                    float angle=i*std::numbers::pi_v<float>/32;
                    auto p=point(c,radius*std::cos(angle),radius*std::sin(angle));
                    if (i) line(prev,p,c==l.innerCos);
                    if (i%16==0 && i<64) line(l.position,p,c==l.innerCos);
                    prev=p;
                }
            }
            for (float sign:{1.f,-1.f}) {
                if (sign<0 && !l.twoSided) break;
                auto tip=point(sign,0,0);
                line(l.position,tip,true);
                for (float side:{-.04f,.04f}) {
                    line(tip,point(.9f*sign,side,0),true);
                    line(tip,point(.9f*sign,0,side),true);
                }
            }
        } else for (int axis=0;axis<3;++axis) {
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
HRESULT bindBrdf(IDirect3DDevice9* d,Com<IDirect3DTexture9>& table,DWORD slot) {
    return bindTable(d,table,slot,magnitudeData);
}
HRESULT LocalLightPass::render(const LightingFrame& frame) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const auto& width=geometry.width;
    const auto& height=geometry.height;
    auto& cfg=effects.lights;
    auto api=d->lpVtbl;
    if (!cfg.catalog) return S_OK;
    auto lights=cfg.catalog->resolve(transformProvider(),lightProvider());
    for (auto& light:lights) {
        auto [x,y,z]=light.position;
        light.position={x*view._11+y*view._21+z*view._31+view._41,
                        x*view._12+y*view._22+z*view._32+view._42,
                        x*view._13+y*view._23+z*view._33+view._43};
        auto rotate=[&](XYZ axis) -> XYZ {
            auto [a,b,c]=axis;
            return {a*view._11+b*view._21+c*view._31,
                    a*view._12+b*view._22+c*view._32,
                    a*view._13+b*view._23+c*view._33};
        };
        if (light.type!=LightType::point) light.direction=rotate(light.direction);
        if (light.type==LightType::area) light.up=rotate(light.up);
        light.intensity*=light.cameraFade(light.position);
    }
    std::erase_if(lights,[&](const auto& light) {
        return light.intensity<=0 || outside(light,projection);
    });
    if (lights.empty() && !selection.index) return S_OK;
    if (FAILED(api->SetDepthStencilSurface(d,nullptr)) || FAILED(api->SetRenderTarget(d,0,color)) ||
        FAILED(api->SetDepthStencilSurface(d,depth))) return E_FAIL;
    for (auto [k,v]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,0u},{D3DRS_STENCILENABLE,0u},
        {D3DRS_ALPHATESTENABLE,0u},{D3DRS_FOGENABLE,0u},{D3DRS_SRGBWRITEENABLE,0u},
        {D3DRS_SCISSORTESTENABLE,0u},{D3DRS_CLIPPLANEENABLE,0u},{D3DRS_COLORWRITEENABLE,7u},
        {D3DRS_MULTISAMPLEANTIALIAS,1u},{D3DRS_MULTISAMPLEMASK,~0u},
        {D3DRS_ALPHABLENDENABLE,1u},{D3DRS_SEPARATEALPHABLENDENABLE,0u},
        {D3DRS_SRCBLEND,D3DBLEND_ONE},{D3DRS_DESTBLEND,D3DBLEND_ONE},{D3DRS_BLENDOP,D3DBLENDOP_ADD}})
        if (FAILED(api->SetRenderState(d,k,v))) return E_FAIL;
    if (selection.index==1) return guides(d,lights,projection,width,height);
    const bool hasArea=std::any_of(lights.begin(),lights.end(),[](auto& l){return l.type==LightType::area;});
    if (hasArea && (FAILED(bindTable(d,ltc[0],4,matrixData)) || FAILED(bindBrdf(d,ltc[1],5))))
        return E_FAIL;
    if (FAILED(frame.resolveScene())) return E_FAIL;
    if (selection.index && FAILED(api->Clear(d,0,nullptr,D3DCLEAR_TARGET,0,1,0))) return E_FAIL;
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
                         projection._33,projection._43,float(selection.index),0};
    if (FAILED(api->SetPixelShaderConstantF(d,1,axes,3)) || FAILED(api->SetPixelShaderConstantF(d,8,screen,2))) return E_FAIL;
    for (auto& light:lights) {
        auto [x,y,z]=light.position;
        auto [r,g,b]=light.color;
        float gain=light.intensity;
        float data[]{x,y,z,1/(light.range*light.range),r*gain,g*gain,b*gain,light.radius*light.radius};
        if (FAILED(api->SetPixelShaderConstantF(d,6,data,2))) return E_FAIL;
        auto [dx,dy,dz]=light.direction;
        const bool area=light.type==LightType::area;
        float cone[]{dx,dy,dz,light.outerCos,light.type==LightType::spot ? 1.f/(light.innerCos-light.outerCos) : 0.f,
                     float(light.twoSided),0,0};
        if (area) {
            auto u=cross(light.up,light.direction);
            float panel[]{u[0],u[1],u[2],light.width*.5f,light.up[0],light.up[1],light.up[2],light.height*.5f};
            if (FAILED(api->SetPixelShaderConstantF(d,12,panel,2))) return E_FAIL;
        }
        if (FAILED(api->SetPixelShaderConstantF(d,10,cone,2))) return E_FAIL;
        auto rect=bounds(light,projection,width,height);
        const ReplayState* prev=nullptr;
        for (size_t i=0;i<states.size();++i) {
            auto& s=states[i];
            auto& m=*s.material;
            if (!m.receives(light)) continue;
            RECT clipped=rect;
            // ReplayState::keys[4] is the original scissor enable state.
            static_assert(ReplayState::keys[4]==D3DRS_SCISSORTESTENABLE);
            if (s.values[4] && !IntersectRect(&clipped,&rect,&s.scissor)) continue;
            s.rim=s.localLightRim;
            auto index=variant(s);
            auto& shader=area ? areaShaders[index] : punctualShaders[index];
            auto code=area ? areaPrograms[index] : punctualPrograms[index];
            if (!shader && FAILED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(code),shader))) return E_FAIL;
            s.shader=shader.get();
            s.values[std::size(ReplayState::keys)-1]=D3DCMP_EQUAL;
            float spec=m.metal==Metal::none ? s.localLightGloss : 1.f;
            // Match the default plastic highlight without coupling lights to ambient tuning.
            float material[]{s.fog[0],s.fog[1],spec,SpecularSettings{}.exponent};
            if (area) {
                const auto& finish=effects.ssr;
                material[3]=m.metal==Metal::none ? finish.plastic : m.metal==Metal::brushed4 ? finish.brushed : finish.polished;
            }
            auto& draw=draws[i];
            bool changed=!prev || s.values[4]!=prev->values[4] || !EqualRect(&s.scissor,&prev->scissor);
            if (FAILED(s.apply(d,prev)) || FAILED(s.bindGloss(d,prev)) ||
                (changed && (FAILED(api->SetRenderState(d,D3DRS_SCISSORTESTENABLE,TRUE)) ||
                             FAILED(api->SetScissorRect(d,&clipped)))) ||
                FAILED(api->SetPixelShaderConstantF(d,5,material,1)) ||
                FAILED(api->DrawIndexedPrimitive(d,draw.type,draw.base,draw.min_vertex,draw.vertex_count,draw.start_index,draw.primitives))) return E_FAIL;
            prev=&s;
        }
    }
    api->SetRenderState(d,D3DRS_SCISSORTESTENABLE,FALSE);
    api->SetTexture(d,2,nullptr);
    api->SetTexture(d,3,nullptr);
    if (hasArea) {
        api->SetTexture(d,4,nullptr);
        api->SetTexture(d,5,nullptr);
    }
    return S_OK;
}
} // namespace lu
