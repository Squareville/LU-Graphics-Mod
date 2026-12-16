#include "gtao.h"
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

constexpr AoMaterial catalog[]{
#include "gtao_materials.inc"
};

// Verify that factoring out the fixed camera leaves an affine model transform.
bool compatible(IDirect3DDevice9* d, const D3DMATRIX& v, const D3DMATRIX& p, int clip, float* xyz=nullptr) {
    using namespace DirectX;
    if (!(p._11 > 0 && p._22 > 0 && p._33 > 1 && p._43 < 0 && p._34 == 1 && p._44 == 0)) return false;
    for (float x : {p._12,p._13,p._14,p._21,p._23,p._24,p._31,p._32,p._41,p._42})
        if (!std::isfinite(x) || std::abs(x) > 1e-6f) return false;
    XMFLOAT4X4 view, projection, bound;
    std::memcpy(&view, &v, sizeof v);
    std::memcpy(&projection, &p, sizeof p);
    if (FAILED(d->lpVtbl->GetVertexShaderConstantF(d, clip, &bound._11, 4))) return false;
    auto inverse = XMMatrixInverse(nullptr, XMLoadFloat4x4(&view) * XMLoadFloat4x4(&projection));
    XMFLOAT4X4 world;
    XMStoreFloat4x4(&world, XMMatrixTranspose(XMLoadFloat4x4(&bound)) * inverse);
    for (auto& row : world.m) for (float value : row)
        if (!std::isfinite(value) || std::abs(value) > 1e8f) return false;
    if (xyz) std::memcpy(xyz,&world._41,3*sizeof(float));
    return std::abs(world._14) <= .001f && std::abs(world._24) <= .001f &&
           std::abs(world._34) <= .001f && std::abs(world._44 - 1) <= .001f;
}

}

static bool captureTexture(IDirect3DDevice9* d,DWORD slot,Com<IDirect3DBaseTexture9>& color,
                           DWORD (&sampler)[D3DSAMP_SRGBTEXTURE]) {
    auto* api=d->lpVtbl;
    IDirect3DBaseTexture9* bound=nullptr;
    if (FAILED(api->GetTexture(d,slot,&bound)) || !bound) return false;
    color.reset(bound);
    if (bound->lpVtbl->GetType(bound)!=D3DRTYPE_TEXTURE) return false;
    auto* tex=reinterpret_cast<IDirect3DTexture9*>(bound);
    D3DSURFACE_DESC desc{};
    if (FAILED(tex->lpVtbl->GetLevelDesc(tex,0,&desc)) ||
        (desc.Usage & (D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET))) return false;
    for (DWORD k=1;k<=D3DSAMP_SRGBTEXTURE;++k)
        if (FAILED(api->GetSamplerState(d,slot,D3DSAMPLERSTATETYPE(k),&sampler[k-1]))) return false;
    return true;
}

// Missing material data leaves the regular 50% composite intact.
void AoState::captureLighting(IDirect3DDevice9* d,bool needRim,bool specular,bool ssr,bool points) {
    const auto& m = *material;
    auto* api = d->lpVtbl;
    DWORD enabled = 0;
    if (FAILED(api->GetRenderState(d,D3DRS_FOGENABLE,&enabled))) return;
    if (enabled) {
        DWORD mode, start, end;
        if (FAILED(api->GetRenderState(d,D3DRS_FOGTABLEMODE,&mode)) || mode!=D3DFOG_LINEAR ||
            FAILED(api->GetRenderState(d,D3DRS_FOGSTART,&start)) ||
            FAILED(api->GetRenderState(d,D3DRS_FOGEND,&end))) return;
        float a=std::bit_cast<float>(start), b=std::bit_cast<float>(end);
        if (!std::isfinite(a) || !std::isfinite(b) || b<a) return;
        // Starbase 3001 uses 1000 for both endpoints. Represent a hard
        // cutoff with one float step so the existing linear shaders work.
        if (a==b) {
            if (b<=0) return;
            a=std::nextafter(b,0.f);
        }
        float slope=-1.f/(b-a), intercept=b/(b-a);
        if (!std::isfinite(slope) || !std::isfinite(intercept)) return;
        fog[0]=slope;
        fog[1]=intercept;
    }
    float scale[4]{1};
    if (m.terrain>=0 && FAILED(api->GetPixelShaderConstantF(d,m.terrain,scale,1))) return;
    if (!std::isfinite(scale[0]) || scale[0]<=0) return;
    if (ssr && m.reflective()) reflection=std::min(scale[0],1.f);
    float spec[4]{};
    if ((points || specular) && m.specular>=0 && SUCCEEDED(api->GetPixelShaderConstantF(d,m.specular,spec,1))) {
        pointGloss=std::clamp(std::max({spec[0],spec[1],spec[2]})*scale[0],0.f,1.f);
    }
    if (specular && m.specular>=0) {
        const auto* sun=vertex+4*m.light;
        const auto* sky=sun-8;
        const auto* ambient=m.ambient ? sun+4 : sky;
        float len=sun[0]*sun[0]+sun[1]*sun[1]+sun[2]*sun[2];
        if (len>0 && std::isfinite(len) && pointGloss>0) {
            // Use specular intensity as the material response. Hue comes from the environment.
            float gain=std::clamp(std::max({spec[0],spec[1],spec[2]}),0.f,1.f)*scale[0];
            for (int k=0;k<3;++k) {
                float channel=(sky[k]+ambient[k])*.5f*gain;
                fill[k]=std::isfinite(channel) ? std::clamp(channel,0.f,1.f) : 0.f;
            }
            fill[3]=std::max({fill[0],fill[1],fill[2]});
        }
    }
    if ((fill[3] || reflection || pointGloss) && m.darkSampler && !captureTexture(d,1,specularMap,specularSampler))
        fill[3]=reflection=pointGloss=0;
    if (!needRim || m.rim==Rim::none) return;
    if (m.pigment>=0 && FAILED(api->GetPixelShaderConstantF(d,m.pigment,pigment,1))) return;
    if (m.sampler && !captureTexture(d,m.sampler,color,sampler)) return;
    control[2]=scale[0];
    control[3]=m.emission==Emission::vertex ? 1.f : 0.f;
    rim=m.rim;
}

bool AoState::capture(IDirect3DDevice9* d, const AoMaterial& m, bool needRim,bool specular,bool ssr,bool points) {
    auto* api = d->lpVtbl;
    material = &m;
    control[0] = m.receiver ? 1.f : 0.f;
    if (m.emission==Emission::uniform || m.emission==Emission::vertex) {
        float emission[4];
        if (FAILED(api->GetPixelShaderConstantF(d,3,emission,1)) || !std::isfinite(emission[0])) return false;
        control[1] = emission[0];
    }
    auto get = [](auto& ref, auto read) {
        typename std::remove_reference_t<decltype(ref)>::pointer ptr = nullptr;
        auto hr = read(&ptr);
        ref.reset(ptr);
        return SUCCEEDED(hr) && ptr;
    };
    D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1];
    UINT length = MAXD3DDECLLENGTH+1, frequency = 0;
    D3DVERTEXBUFFER_DESC vd{};
    D3DINDEXBUFFER_DESC id{};
    if (!get(decl,[&](auto out){ return api->GetVertexDeclaration(d,out); }) ||
        FAILED(decl->lpVtbl->GetDeclaration(decl.get(),elements,&length)) ||
        length<2 || length>std::size(elements) || elements[length-1].Stream!=0xff) return false;
    for (UINT i=0;i+1<length;++i) if (elements[i].Stream != 0) return false;
    if (!get(vb,[&](auto out){ return api->GetStreamSource(d,0,out,&offset,&stride); }) || !stride ||
        FAILED(api->GetStreamSourceFreq(d,0,&frequency)) || frequency!=1 ||
        FAILED(vb->lpVtbl->GetDesc(vb.get(),&vd)) || (vd.Usage & D3DUSAGE_DYNAMIC) ||
        !get(ib,[&](auto out){ return api->GetIndices(d,out); }) ||
        FAILED(ib->lpVtbl->GetDesc(ib.get(),&id)) || (id.Usage & D3DUSAGE_DYNAMIC) ||
        !get(vs,[&](auto out){ return api->GetVertexShader(d,out); }) ||
        FAILED(api->GetVertexShaderConstantF(d,0,vertex,70)) ||
        FAILED(api->GetScissorRect(d,&scissor))) return false;
    for (size_t i=0;i<std::size(keys);++i)
        if (FAILED(api->GetRenderState(d,keys[i],&values[i]))) return false;
    if (usesColor() && !captureTexture(d,0,color,sampler)) return false;
    if (points || (needRim && m.rim!=Rim::none) || (specular && m.specular>=0) || (ssr && m.reflective()))
        captureLighting(d,needRim || points,specular,ssr,points);
    return values[std::size(keys)-1]==D3DCMP_LESS || values[std::size(keys)-1]==D3DCMP_LESSEQUAL;
}

HRESULT AoState::apply(IDirect3DDevice9* d,const AoState* prev) const {
    auto* api = d->lpVtbl;
    if ((!prev || decl != prev->decl) && FAILED(api->SetVertexDeclaration(d,decl.get()))) return E_FAIL;
    if (!prev && FAILED(api->SetStreamSourceFreq(d,0,1))) return E_FAIL;
    if ((!prev || vb != prev->vb || offset != prev->offset || stride != prev->stride) &&
        FAILED(api->SetStreamSource(d,0,vb.get(),offset,stride))) return E_FAIL;
    if ((!prev || ib != prev->ib) && FAILED(api->SetIndices(d,ib.get()))) return E_FAIL;
    if ((!prev || vs != prev->vs) && FAILED(api->SetVertexShader(d,vs.get()))) return E_FAIL;
    if (FAILED(api->SetVertexShaderConstantF(d,0,vertex,70))) return E_FAIL;
    if ((!prev || std::memcmp(&scissor,&prev->scissor,sizeof scissor)) &&
        FAILED(api->SetScissorRect(d,&scissor))) return E_FAIL;
    for (size_t i=0;i<std::size(keys);++i) {
        if (prev && values[i] == prev->values[i]) continue;
        if (FAILED(api->SetRenderState(d,keys[i],values[i]))) return E_FAIL;
    }
    if ((!prev || prev->shader != shader) && FAILED(api->SetPixelShader(d,shader))) return E_FAIL;
    if ((!prev || std::memcmp(prev->control,control,sizeof control)) &&
        FAILED(api->SetPixelShaderConstantF(d,0,control,1))) return E_FAIL;
    if (usesColor()) {
        if ((!prev || !prev->usesColor() || prev->color!=color) &&
            FAILED(api->SetTexture(d,1,color.get()))) return E_FAIL;
        for (DWORD k=1;k<=D3DSAMP_SRGBTEXTURE;++k) {
            if (prev && prev->usesColor() && prev->sampler[k-1]==sampler[k-1]) continue;
            if (FAILED(api->SetSamplerState(d,1,D3DSAMPLERSTATETYPE(k),sampler[k-1]))) return E_FAIL;
        }
    }
    if (rim!=Rim::none) {
        if ((!prev || prev->rim==Rim::none || std::memcmp(fog,prev->fog,sizeof fog)) &&
            FAILED(api->SetPixelShaderConstantF(d,5,fog,1))) return E_FAIL;
        if (rim==Rim::brick && (!prev || prev->rim!=rim || std::memcmp(pigment,prev->pigment,sizeof pigment)) &&
            FAILED(api->SetPixelShaderConstantF(d,4,pigment,1))) return E_FAIL;
        if (color) {
            bool valid=prev && prev->rim!=Rim::none && prev->color;
            if ((!valid || prev->color!=color) && FAILED(api->SetTexture(d,0,color.get()))) return E_FAIL;
            for (DWORD k=1;k<=D3DSAMP_SRGBTEXTURE;++k) {
                if (valid && prev->sampler[k-1]==sampler[k-1]) continue;
                if (FAILED(api->SetSamplerState(d,0,D3DSAMPLERSTATETYPE(k),sampler[k-1]))) return E_FAIL;
            }
        }
    }
    return S_OK;
}

bool modelOrigin(IDirect3DDevice9* d,int clip,float* xyz) {
    D3DMATRIX v{},p{};
    return SUCCEEDED(d->lpVtbl->GetTransform(d,D3DTS_VIEW,&v)) &&
           SUCCEEDED(d->lpVtbl->GetTransform(d,D3DTS_PROJECTION,&p)) && compatible(d,v,p,clip,xyz);
}

const AoMaterial* lookupMaterial(std::string_view ps,std::string_view vs) {
    static constexpr AoMaterial flair{
        "866d90f4c25b911f1484ba38d5dbc6d1df4b96e6b611fb381e5b57ae166a7726",
        "60008340ac3650e8ec3a915342d92e38b685a16dbdb322b1b8d69284e052c8db",
        0,-1,Caster::other,true};
    static constexpr AoMaterial distantFlair{
        flair.ps,"0924a5b8ca5fb142c0dc27eefa3b414113500a745a2a411f9c021f2358b8e78c",
        0,-1,Caster::other,true};
    if (ps==flair.ps && vs==flair.vs) return &flair;
    if (ps==flair.ps && vs==distantFlair.vs) return &distantFlair;
    const auto key = std::pair{ps,vs};
    auto m = std::lower_bound(std::begin(catalog),std::end(catalog),key,
        [](const AoMaterial& a, auto k){ return std::pair{a.ps,a.vs} < k; });
    if (m == std::end(catalog) || m->ps != ps || m->vs != vs) return nullptr;
    return m;
}

static bool looseMaterial(const AoMaterial& m) {
    return m.ps=="0e8cfd7e2574ce125a6eba2742a184a158ebc3ce9a175c310c12b6c47da081ef" &&
           m.vs=="8d9736fa025dc87c8f19a01aa255d1cd8c8dbf62bb2e41bd95d2ce065660022a";
}

void Gtao::record(IDirect3DDevice9* d, std::string_view ps, std::string_view vs, IndexedReplay draw) try {
    if (failed || vs.empty()) return;
    auto m=lookupMaterial(ps,vs);
    if (!m) return;
    auto* api = d->lpVtbl;
    DWORD alpha=0;
    if (FAILED(api->GetRenderState(d,D3DRS_ALPHATESTENABLE,&alpha))) return;
    const bool flair=ps=="866d90f4c25b911f1484ba38d5dbc6d1df4b96e6b611fb381e5b57ae166a7726";
    if (alpha) {
        // Only verified, depth-writing texture * diffuse alpha shaders.
        const bool basic=ps=="59c4d353447e8f6122efebae6b0d3ecc1bfe6f5d40a0bfe6e5829df2ed86d08e" &&
            (vs=="b8347a87037a69d9436408175a54eea8fa9fa1d4615f0ca1a730ca9521e2ed11" ||
             vs=="ec6dc279294504ca389a209809034cacae12f14a03b47a20d202890df3d8e8ef");
        DWORD func=0,ref=0;
        if ((!shadows && !classifyDraws && !shadowSettings.lights.active()) || (!flair && !basic) ||
            FAILED(api->GetRenderState(d,D3DRS_ALPHAFUNC,&func)) || func!=D3DCMP_GREATEREQUAL ||
            FAILED(api->GetRenderState(d,D3DRS_ALPHAREF,&ref)) || ref!=127) return;
    } else if (flair) return;
    DWORD color = 0;
    for (auto [state, expected] : {std::pair{D3DRS_ZENABLE,1u}, {D3DRS_ZWRITEENABLE,1u},
         {D3DRS_STENCILENABLE,0u}, {D3DRS_ALPHABLENDENABLE,0u}, {D3DRS_SRGBWRITEENABLE,0u},
         {D3DRS_CLIPPLANEENABLE,0u}, {D3DRS_MULTISAMPLEMASK,~0u}}) {
        DWORD value = 0;
        if (FAILED(api->GetRenderState(d,state,&value)) || value != expected) return;
    }
    if (FAILED(api->GetRenderState(d,D3DRS_COLORWRITEENABLE,&color)) || (color & 7)!=7) return;
    D3DMATRIX v{}, p{};
    D3DVIEWPORT9 vp{};
    if (FAILED(api->GetViewport(d,&vp)) || vp.X || vp.Y || vp.Width != width || vp.Height != height || vp.MinZ != 0 || vp.MaxZ != 1 ||
        FAILED(api->GetTransform(d,D3DTS_VIEW,&v)) || FAILED(api->GetTransform(d,D3DTS_PROJECTION,&p)) ||
        !compatible(d,v,p,m->clip)) return;
    if (!draws.empty() && (std::memcmp(&v,&view,sizeof v) || std::memcmp(&p,&projection,sizeof p))) return;
    view = v;
    projection = p;
    if (draws.size() >= 4096) { failed = true; return; }
    auto& state = states.emplace_back();
    state.cutout=alpha!=0;
    if (!state.capture(d,*m,needRim,shadowSettings.specular.enabled || shadowSettings.specular.debug,
                       shadowSettings.ssr.enabled || shadowSettings.ssr.debug,shadowSettings.lights.active())) { states.pop_back(); return; }
    state.pointRim=state.rim;
    if (state.cutout) state.control[0]=1;
    state.equipment=m->caster==Caster::item;
    if (m->caster!=Caster::other) state.group=Group::characters;
    if (!state.cutout && (shadows || classifyDraws) && m->world_normal &&
        (draw.type==D3DPT_TRIANGLELIST || draw.type==D3DPT_TRIANGLESTRIP) && !looseMaterial(*m)) {
        auto role=rigidRole(draw.type==D3DPT_TRIANGLESTRIP,draw.vertex_count,draw.primitives);
        if (m->caster!=Caster::other && role!=Rigid::vehicle && role!=Rigid::misc) role=Rigid::other;
        if (role==Rigid::vehicle) state.group=Group::vehicles;
        if (role==Rigid::misc) state.group=Group::misc;
        if (role==Rigid::gear || role==Rigid::body) state.group=Group::characters;
        if (role==Rigid::smash && m->rim!=Rim::brick) state.group=Group::smashables;
        if (role==Rigid::texturedSmash && m->sampler) {
            IDirect3DBaseTexture9* bound=nullptr;
            if (SUCCEEDED(api->GetTexture(d,m->sampler,&bound)) && bound) state.group=Group::smashables;
            Com<IDirect3DBaseTexture9> release(bound);
        }
        if (role!=Rigid::other && state.group!=Group::other) {
            state.equipment=role==Rigid::gear || role==Rigid::vehicle;
            state.rule="mesh";
        }
    }
    draws.push_back(std::move(draw));
    receivers |= m->receiver || state.cutout || shadowSettings.lights.active();
} catch (const std::bad_alloc&) { failed = true; }

HRESULT Gtao::prepare(IDirect3DDevice9* d, const D3DSURFACE_DESC& desc, bool onlyShadow) {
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

HRESULT AoState::bindGloss(IDirect3DDevice9* d,const AoState* prev) const {
    if (!specularMap) return S_OK;
    auto* api=d->lpVtbl;
    if ((!prev || prev->specularMap!=specularMap) && FAILED(api->SetTexture(d,1,specularMap.get())))
        return E_FAIL;
    for (DWORD k=1;k<=D3DSAMP_SRGBTEXTURE;++k) {
        if (prev && prev->specularMap && prev->specularSampler[k-1]==specularSampler[k-1]) continue;
        if (FAILED(api->SetSamplerState(d,1,D3DSAMPLERSTATETYPE(k),specularSampler[k-1]))) return E_FAIL;
    }
    return S_OK;
}

// Add only on the original opaque depth samples, after sunlight shadows and
// before GTAO. No extra render target or depth resolve is required.
HRESULT Gtao::addSpecular(IDirect3DDevice9* d,IDirect3DSurface9* color,IDirect3DSurface9* depth,bool debug) {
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
    const AoState* prev=nullptr;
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
        s.values[std::size(AoState::keys)-1]=D3DCMP_EQUAL;
        if (FAILED(s.apply(d,prev)) || FAILED(api->SetPixelShaderConstantF(d,5,params,3)) ||
            FAILED(api->DrawIndexedPrimitive(d,draw.type,draw.base,draw.min_vertex,draw.vertex_count,draw.start_index,draw.primitives))) return E_FAIL;
        prev=&s;
    }
    return S_OK;
}

HRESULT Gtao::render(IDirect3DDevice9* d, IDirect3DSurface9* color, IDirect3DSurface9* depth, AoView mode) {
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
        bricks.begin();
        if (shadows || classify) {
            if (classify || !shadowSettings.everything) resolveOwners(*this);
            for (size_t i=0;i<states.size();++i) {
                auto& s=states[i];
                const auto& m=*s.material;
                // This rigid brick pair outputs world space using c4..c6.
                if (s.group==Group::other && (!s.owners.first || s.owners.conflict) && draws[i].type==D3DPT_TRIANGLELIST && looseMaterial(m))
                    bricks.add(i,draws[i].vertex_count,draws[i].primitives,s.vertex+16);
            }
        }
        bricks.finish([&](size_t i){
            states[i].group=Group::smashables;
            states[i].rule="moving brick";
        });
        for (auto& s:states)
            s.selected=!s.cutout && (shadowSettings.everything || shadowSettings.groups.allows(s.group));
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
                    state.values[std::size(AoState::keys)-1]=D3DCMP_EQUAL;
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
            const bool down=(GetAsyncKeyState('P')&0x8000)!=0;
            const bool pick=down && !pickDown && (GetAsyncKeyState(VK_CONTROL)&0x8000);
            pickDown=down;
            D3DDEVICE_CREATION_PARAMETERS cp{};
            RECT area{};
            POINT pt{};
            if (pick && SUCCEEDED(api->GetCreationParameters(d,&cp)) && cp.hFocusWindow==GetForegroundWindow() &&
                GetCursorPos(&pt) && ScreenToClient(cp.hFocusWindow,&pt) &&
                GetClientRect(cp.hFocusWindow,&area) && PtInRect(&area,pt)) {
                pt.x=LONG(uint64_t(pt.x)*w/area.right);
                pt.y=LONG(uint64_t(pt.y)*h/area.bottom);
                if (SUCCEEDED(replay(true))) inspectPixel(*this,d,color,pt);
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
