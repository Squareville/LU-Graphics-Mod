#include "geometry.h"
#include <DirectXMath.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace lu {
namespace {
constexpr ReplayMaterial catalog[]{
#include "generated/replay_materials.inc"
};

// Verify that factoring out the fixed camera leaves an affine model transform.
bool compatible(IDirect3DDevice9* d, const D3DMATRIX& v, const D3DMATRIX& p, int clip, float* xyz=nullptr,D3DMATRIX* matrix=nullptr) {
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
    if (matrix) std::memcpy(matrix,&world,sizeof world);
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
void ReplayState::captureLighting(IDirect3DDevice9* d,const CaptureOptions& options) {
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
    if (options.reflections && m.reflective()) reflection=std::min(scale[0],1.f);
    float spec[4]{};
    if ((options.lights || options.specular) && m.specular>=0 && SUCCEEDED(api->GetPixelShaderConstantF(d,m.specular,spec,1))) {
        localLightGloss=std::clamp(std::max({spec[0],spec[1],spec[2]})*scale[0],0.f,1.f);
    }
    if (options.specular && m.specular>=0) {
        const auto* sun=vertex+4*m.light;
        const auto* sky=sun-8;
        const auto* ambient=m.ambient ? sun+4 : sky;
        float len=sun[0]*sun[0]+sun[1]*sun[1]+sun[2]*sun[2];
        if (len>0 && std::isfinite(len) && localLightGloss>0) {
            // Use specular intensity as the material response. Hue comes from the environment.
            float gain=std::clamp(std::max({spec[0],spec[1],spec[2]}),0.f,1.f)*scale[0];
            for (int k=0;k<3;++k) {
                float channel=(sky[k]+ambient[k])*.5f*gain;
                fill[k]=std::isfinite(channel) ? std::clamp(channel,0.f,1.f) : 0.f;
            }
            fill[3]=std::max({fill[0],fill[1],fill[2]});
        }
    }
    if ((fill[3] || reflection || localLightGloss) && m.darkSampler && !captureTexture(d,1,specularMap,specularSampler))
        fill[3]=reflection=localLightGloss=0;
    if ((!options.rim && !options.lights) || m.rim==Rim::none) return;
    if (m.pigment>=0 && FAILED(api->GetPixelShaderConstantF(d,m.pigment,pigment,1))) return;
    if (m.sampler && !captureTexture(d,m.sampler,color,sampler)) return;
    control[2]=scale[0];
    control[3]=m.emission==Emission::vertex ? 1.f : 0.f;
    rim=m.rim;
}

bool ReplayState::capture(IDirect3DDevice9* d, const ReplayMaterial& m, const CaptureOptions& options) {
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
    if (options.lights || (options.rim && m.rim!=Rim::none) ||
        (options.specular && m.specular>=0) || (options.reflections && m.reflective()))
        captureLighting(d,options);
    return values[std::size(keys)-1]==D3DCMP_LESS || values[std::size(keys)-1]==D3DCMP_LESSEQUAL;
}

HRESULT ReplayState::apply(IDirect3DDevice9* d,const ReplayState* prev) const {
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

bool modelOrigin(IDirect3DDevice9* d,int clip,float* xyz,D3DMATRIX* matrix) {
    D3DMATRIX v{},p{};
    return SUCCEEDED(d->lpVtbl->GetTransform(d,D3DTS_VIEW,&v)) &&
           SUCCEEDED(d->lpVtbl->GetTransform(d,D3DTS_PROJECTION,&p)) && compatible(d,v,p,clip,xyz,matrix);
}

const ReplayMaterial* lookupMaterial(std::string_view ps,std::string_view vs) {
    static constexpr ReplayMaterial flair{
        "866d90f4c25b911f1484ba38d5dbc6d1df4b96e6b611fb381e5b57ae166a7726",
        "60008340ac3650e8ec3a915342d92e38b685a16dbdb322b1b8d69284e052c8db",
        0,-1,Caster::other,true};
    static constexpr ReplayMaterial distantFlair{
        flair.ps,"0924a5b8ca5fb142c0dc27eefa3b414113500a745a2a411f9c021f2358b8e78c",
        0,-1,Caster::other,true};
    if (ps==flair.ps && vs==flair.vs) return &flair;
    if (ps==flair.ps && vs==distantFlair.vs) return &distantFlair;
    const auto key = std::pair{ps,vs};
    auto m = std::lower_bound(std::begin(catalog),std::end(catalog),key,
        [](const ReplayMaterial& a, auto k){ return std::pair{a.ps,a.vs} < k; });
    if (m == std::end(catalog) || m->ps != ps || m->vs != vs) return nullptr;
    return m;
}

static bool looseMaterial(const ReplayMaterial& m) {
    return m.ps=="0e8cfd7e2574ce125a6eba2742a184a158ebc3ce9a175c310c12b6c47da081ef" &&
           m.vs=="8d9736fa025dc87c8f19a01aa255d1cd8c8dbf62bb2e41bd95d2ce065660022a";
}

void GeometryReplay::record(IDirect3DDevice9* d, std::string_view ps, std::string_view vs, IndexedReplay draw) try {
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
        if ((!options.casters && !options.lights) || (!flair && !basic) ||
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
    if (!state.capture(d,*m,options)) { states.pop_back(); return; }
    state.localLightRim=state.rim;
    if (state.cutout) state.control[0]=1;
    state.equipment=m->caster==Caster::item;
    if (m->caster!=Caster::other) state.group=Group::characters;
    if (!state.cutout && (options.casters || options.characterProbes) && m->world_normal &&
        (draw.type==D3DPT_TRIANGLELIST || draw.type==D3DPT_TRIANGLESTRIP) && !looseMaterial(*m)) {
        const bool hairMaterial=ps=="3cb1e0994afff5c4ea912f6544f6234c386069cf4a97e4dd9fa22d02515a0de6" &&
            vs=="8d9736fa025dc87c8f19a01aa255d1cd8c8dbf62bb2e41bd95d2ce065660022a";
        auto role=rigidRole(draw.type==D3DPT_TRIANGLESTRIP,draw.vertex_count,draw.primitives,hairMaterial);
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
    receivers |= m->receiver || state.cutout || options.lights || state.reflection>0;
} catch (const std::bad_alloc&) { failed = true; }

HRESULT ReplayState::bindGloss(IDirect3DDevice9* d,const ReplayState* prev) const {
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

void GeometryReplay::classify(const Categories& groups) {
    bricks.begin();
    if (options.casters || options.characterProbes) resolveOwners(*this);
    if (options.casters) {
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
        s.selected=!s.cutout && groups.allows(s.group);
}
} // namespace lu
