#include "lighting.h"
#include <bcrypt.h>
#include <cstring>

namespace lu {
namespace {
#include "PlasticMask.h"
#include "VertexMask.h"
#include "MappedMask.h"
#include "DualMask.h"
#include "BlurReflection.h"
#include "Metal2.h"
#include "Metal3.h"
#include "Metal4.h"
#include "ReduceDepth.h"
#include "TraceRays.h"
#include "ComposeReflection.h"

bool ensure(IDirect3DDevice9* d,const BYTE* code,Com<IDirect3DPixelShader9>& shader) {
    return shader || SUCCEEDED(create_pixel_shader(d,reinterpret_cast<const DWORD*>(code),shader));
}
}

bool glossDigest(IDirect3DTexture9* t,const D3DSURFACE_DESC& desc,BYTE (&digest)[32]) {
    if (desc.Usage&(D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET)) return false;
    UINT rows=desc.Height, pitch=desc.Width;
    switch (desc.Format) {
    case D3DFMT_DXT1: case D3DFMT_DXT3: case D3DFMT_DXT5:
        rows=(rows+3)/4;
        pitch=((pitch+3)/4)*(desc.Format==D3DFMT_DXT1 ? 8 : 16);
        break;
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_A8B8G8R8: pitch*=4; break;
    case D3DFMT_A4R4G4B4: case D3DFMT_A1R5G5B5: case D3DFMT_R5G6B5: pitch*=2; break;
    case D3DFMT_A8: case D3DFMT_L8: break;
    default: return false;
    }
    D3DLOCKED_RECT lock{};
    if (FAILED(t->lpVtbl->LockRect(t,0,&lock,nullptr,D3DLOCK_READONLY))) return false;
    BCRYPT_HASH_HANDLE hash{};
    bool ok=false;
    if (lock.Pitch>=int(pitch) && BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&hash,nullptr,0,nullptr,0,0)>=0) {
        UINT row=0;
        for (;row<rows;++row)
            if (BCryptHashData(hash,static_cast<BYTE*>(lock.pBits)+row*lock.Pitch,pitch,0)<0) break;
        ok=row==rows && BCryptFinishHash(hash,digest,sizeof digest,0)>=0;
        BCryptDestroyHash(hash);
    }
    return SUCCEEDED(t->lpVtbl->UnlockRect(t,0)) && ok;
}

// Cache on the resource so the result expires with it, even if its address is reused.
bool stockMinifigGloss(IDirect3DBaseTexture9* texture) {
    if (!texture || texture->lpVtbl->GetType(texture)!=D3DRTYPE_TEXTURE) return false;
    static constexpr GUID key{0x0f872816,0xaf24,0x4931,{0xa7,0x61,0x43,0x47,0xd1,0x60,0x7c,0x2e}};
    DWORD match=0, size=sizeof match;
    auto* t=reinterpret_cast<IDirect3DTexture9*>(texture);
    auto* api=t->lpVtbl;
    if (SUCCEEDED(api->GetPrivateData(t,key,&match,&size))) return match!=0;
    D3DSURFACE_DESC desc{};
    if (FAILED(api->GetLevelDesc(t,0,&desc)) || desc.Format!=D3DFMT_DXT5 ||
        desc.Width!=512 || desc.Height!=512 || (desc.Usage&(D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET)))
        return false;

    // mesh/minifig/minifig_ks.dds, SHA-256 of the DXT5 blocks without row padding.
    constexpr BYTE stock[]{0x80,0x47,0x53,0x0c,0x76,0x0c,0xf6,0xe0,0x79,0x38,0x7f,0x6b,0xb8,0xb1,0x11,0x47,
                           0x2e,0xf0,0x4e,0x15,0x74,0x73,0x5f,0xa1,0x8d,0x9e,0xf3,0x71,0x75,0x05,0x01,0x5e};
    // Wonderland 1.10.64 live minifig sampler 1, distinct from the loose DDS.
    constexpr BYTE live[]{0x06,0xaf,0xc6,0xfb,0xf6,0x8a,0xfe,0xca,0x98,0x05,0x4d,0x71,0x07,0xda,0xd7,0x20,
                          0xfc,0xbd,0xa0,0x34,0xa6,0x3e,0x16,0x79,0xe6,0xae,0x06,0x18,0x11,0x42,0x25,0x77};
    BYTE digest[32]{};
    match=glossDigest(t,desc,digest) &&
          (std::memcmp(stock,digest,sizeof stock)==0 || std::memcmp(live,digest,sizeof live)==0);
    api->SetPrivateData(t,key,&match,sizeof match,0);
    return match!=0;
}

HRESULT Lighting::reflectScene(IDirect3DDevice9* d,IDirect3DSurface9* color,IDirect3DSurface9* depth) {
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const auto& width=geometry.width;
    const auto& height=geometry.height;
    const auto& cfg=shadowSettings.ssr;
    auto* api=d->lpVtbl;
    if (!ensure(d,ReduceDepth,reduceDepth) || !ensure(d,TraceRays,traceRays) ||
        !ensure(d,BlurReflection,blurReflection) || !ensure(d,ComposeReflection,composeReflection)) return E_FAIL;
    // The AO composite has consumed raw visibility. Reuse that RGBA8 target.
    for (DWORD slot=0;slot<4;++slot) api->SetTexture(d,slot,nullptr);
    if (FAILED(api->SetDepthStencilSurface(d,nullptr)) || FAILED(api->SetRenderTarget(d,0,t.raw.surface.get())) ||
        FAILED(api->SetDepthStencilSurface(d,t.depth.surface.get()))) return E_FAIL;
    for (auto [k,v]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ALPHABLENDENABLE,0u},
                     {D3DRS_ALPHATESTENABLE,0u},{D3DRS_STENCILENABLE,0u},{D3DRS_FOGENABLE,0u}})
        if (FAILED(api->SetRenderState(d,k,v))) return E_FAIL;
    const float axes[]{view._11,view._21,view._31,0,view._12,view._22,view._32,0,view._13,view._23,view._33,view._43};
    if (FAILED(api->SetPixelShaderConstantF(d,1,axes,3))) return E_FAIL;
    const ReplayState* prev=nullptr;
    HRESULT hr=draw_depth_equal_replay(d,t.raw,draws,[&](size_t i)->HRESULT {
        auto& s=states[i];
        if (!s.reflection) return S_FALSE;
        auto& m=*s.material;
        const BYTE* programs[]{PlasticMask,VertexMask,MappedMask,Metal2,Metal3,Metal4,DualMask};
        size_t index=m.plastic==PlasticReplay::dualUV ? 6 :
            m.metal!=Metal::none ? 2+size_t(m.metal) : m.darkSampler ?
            (stockMinifigGloss(s.specularMap.get()) ? 0 : 2) : m.emission==Emission::vertex ? 1 : 0;
        if (!ensure(d,programs[index],reflectionMasks[index])) return E_FAIL;
        s.shader=reflectionMasks[index].get();
        s.rim=Rim::none;
        s.control[0]=m.metal==Metal::none ? cfg.plastic : m.metal==Metal::brushed4 ? cfg.brushed : cfg.polished;
        s.control[2]=s.reflection;
        s.values[std::size(ReplayState::keys)-1]=D3DCMP_EQUAL;
        if (FAILED(api->SetRenderState(d,D3DRS_COLORWRITEENABLE,15)) ||
            FAILED(api->SetPixelShaderConstantF(d,5,s.fog,1)) || FAILED(s.apply(d,prev)) ||
            FAILED(s.bindGloss(d,prev))) return E_FAIL;
        prev=&s;
        return S_OK;
    });
    if (FAILED(hr)) return hr;

    // Take a fresh snapshot after GTAO, including bounce, before any SSR.
    if (!t.scene.surface && FAILED(create_texture_target(d,width,height,t.scene))) return E_FAIL;
    if (FAILED(api->StretchRect(d,color,nullptr,t.scene.surface.get(),nullptr,D3DTEXF_NONE))) return E_FAIL;
    auto& hit=t.reflections;
    UINT traceWidth=cfg.fullResolution ? width : (width+1)/2;
    UINT traceHeight=cfg.fullResolution ? height : (height+1)/2;
    if (!hit.surface && FAILED(create_texture_target(d,traceWidth,traceHeight,hit,D3DFMT_A8R8G8B8)))
        return E_FAIL;
    // Keep the original ray lengths available through both blur axes and reconstruction.
    auto& distance=t.hitDistance;
    if (!distance.surface && FAILED(create_texture_target(d,hit.width,hit.height,distance,D3DFMT_R32F)))
        return E_FAIL;
    const float stride=cfg.fullResolution ? 1.f : 2.f;
    auto first=[&](UINT extent) { return cfg.fullResolution || extent%2 ? 0.f : 1.f; };
    float params[]{1/projection._11,1/projection._22,-projection._43/projection._33,cfg.distance,
        1.f/width,1.f/height,1.f/hit.width,1.f/hit.height,cfg.strength,float(16<<cfg.quality),float(cfg.debug),0,
        stride,stride,first(width),first(height)};
    // 2x2 through 128x128 cells in native pixels, even at half trace resolution.
    // Separate targets keep the last row and column at odd dimensions.
    IDirect3DTexture9* scene[1+std::tuple_size_v<decltype(t.hierarchy)>]{t.scene.texture.get()};
    TextureTarget* src=&t.linear;
    for (size_t i=0;i<t.hierarchy.size();++i) {
        auto& level=t.hierarchy[i];
        if (!level.surface && FAILED(create_texture_target(d,(src->width+1)/2,(src->height+1)/2,
            level,D3DFMT_G32R32F))) return E_FAIL;
        float reduce[]{1.f/src->width,1.f/src->height,float(level.width),float(level.height),
                       i==0 ? 1.f : 0.f,0,0,0};
        if (FAILED(hr=draw_pixel_pass(d,level.surface.get(),level.width,level.height,reduceDepth.get(),
            src->texture.get(),D3DTEXF_POINT,reduce))) return hr;
        scene[i+1]=level.texture.get();
        src=&level;
    }
    if (FAILED(hr=draw_pixel_pass(d,hit.surface.get(),hit.width,hit.height,traceRays.get(),
        t.linear.texture.get(),D3DTEXF_POINT,params,t.raw.texture.get(),false,scene,true,nullptr,nullptr,false,false,16,distance.surface.get())))
        return hr;
    auto& scratch=t.reflectionScratch;
    if (!scratch.surface && FAILED(create_texture_target(d,hit.width,hit.height,scratch,D3DFMT_A8R8G8B8)))
        return E_FAIL;
    for (int axis=0;axis<2 && cfg.debug!=6;++axis) {
        params[11]=float(axis);
        IDirect3DTexture9* source[]{(axis ? scratch : hit).texture.get(),distance.texture.get()};
        if (FAILED(hr=draw_pixel_pass(d,(axis ? hit : scratch).surface.get(),hit.width,hit.height,
            blurReflection.get(),t.linear.texture.get(),D3DTEXF_POINT,params,t.raw.texture.get(),false,source,true)))
            return hr;
    }
    params[11]=cfg.grazing;
    IDirect3DTexture9* inputs[]{hit.texture.get(),distance.texture.get(),t.depth.texture.get()};
    return draw_pixel_pass(d,color,width,height,composeReflection.get(),t.linear.texture.get(),D3DTEXF_POINT,
        params,t.raw.texture.get(),true,inputs,false,nullptr,depth,cfg.debug!=0,true);
}
} // namespace lu
