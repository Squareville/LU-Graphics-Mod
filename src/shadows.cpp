#include "lighting_passes.h"
#include "visibility.h"
#include "../shared/mod_paths.h"
#include <DirectXMath.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <cstdio>

namespace lu {
namespace {
#include "MailboxVS.h"

struct MailboxDraw {
    uint64_t object;
    D3DMATRIX world;
    Com<IDirect3DVertexBuffer9> vb;
    Com<IDirect3DIndexBuffer9> ib;
};

struct Mailboxes {
    const GeometryReplay& geo;
    const D3DMATRIX& light;
    std::vector<MailboxDraw> draws;

    static void __cdecl observe(void* context,const lot::Visibility& row) {
        auto& list=*static_cast<Mailboxes*>(context);
        const auto& b=row.mesh;
        if (!b.vb || !b.ib) return;
        auto& g=list.geo;
        bool submitted=std::any_of(g.states.begin(),g.states.end(),[&](const auto& s){
            return s.vb.get()==b.vb && s.ib.get()==b.ib;
        });
        if (!mailboxCandidate(row,overlapsView(row.sphere,g.view,g.projection),
                overlapsView(row.sphere,g.view,list.light),submitted)) return;
        for (auto& other:list.draws) if (other.object==b.object) return;
        D3DMATRIX world;
        if (!mailboxWorld(row.world,world)) return;
        // Take references while the binding is valid. No history across frames.
        auto vb=static_cast<IDirect3DVertexBuffer9*>(const_cast<void*>(b.vb));
        auto ib=static_cast<IDirect3DIndexBuffer9*>(const_cast<void*>(b.ib));
        D3DVERTEXBUFFER_DESC v{};
        D3DINDEXBUFFER_DESC i{};
        if (FAILED(vb->lpVtbl->GetDesc(vb,&v)) || FAILED(ib->lpVtbl->GetDesc(ib,&i)) ||
            v.Size<991*36 || i.Format!=D3DFMT_INDEX16 || i.Size<918*3*2) return;
        vb->lpVtbl->AddRef(vb);
        ib->lpVtbl->AddRef(ib);
        list.draws.push_back({b.object,world,Com<IDirect3DVertexBuffer9>(vb),Com<IDirect3DIndexBuffer9>(ib)});
    }

    void collect(const Categories& groups) {
        if (!geo.catalog) return;
        auto info=geo.catalog->objects.find(3964);
        if (info==geo.catalog->objects.end() || !groups.allows(info->second.group)) return;
        auto visit=mailboxProvider();
        lot::Stats stats{};
        if (!visit || visit(this,observe,&stats)!=0 || stats.faults) draws.clear();
    }

    void submit(IDirect3DDevice9* d,ShadowPass& pass) const {
        if (draws.empty()) return;
        using namespace DirectX;
        auto a=d->lpVtbl;
        if (!pass.mailboxVS) {
            IDirect3DVertexShader9* vs=nullptr;
            if (FAILED(a->CreateVertexShader(d,reinterpret_cast<const DWORD*>(MailboxVS),&vs))) return;
            pass.mailboxVS.reset(vs);
        }
        if (!pass.mailboxLayout) {
            const D3DVERTEXELEMENT9 elements[]{
                {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},D3DDECL_END()};
            IDirect3DVertexDeclaration9* decl=nullptr;
            if (FAILED(a->CreateVertexDeclaration(d,elements,&decl))) return;
            pass.mailboxLayout.reset(decl);
        }
        if (FAILED(a->SetVertexDeclaration(d,pass.mailboxLayout.get())) ||
            FAILED(a->SetVertexShader(d,pass.mailboxVS.get()))) return;
        XMFLOAT4X4 view,projection;
        std::memcpy(&view,&geo.view,sizeof view);
        std::memcpy(&projection,&light,sizeof projection);
        for (const auto& draw:draws) {
            XMFLOAT4X4 world,matrix;
            std::memcpy(&world,&draw.world,sizeof world);
            XMStoreFloat4x4(&matrix,XMLoadFloat4x4(&world)*XMLoadFloat4x4(&view)*XMLoadFloat4x4(&projection));
            if (SUCCEEDED(a->SetStreamSource(d,0,draw.vb.get(),0,36)) &&
                SUCCEEDED(a->SetIndices(d,draw.ib.get())) &&
                SUCCEEDED(a->SetVertexShaderConstantF(d,0,&matrix._11,4)) &&
                SUCCEEDED(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,991,0,918)))
                pass.report.independent.push_back(draw.object);
        }
    }
};

#include "ReceiverPlain.h"
#include "ReceiverUnlit.h"
#include "ReceiverUnlitTexture.h"
#include "ReceiverCutout.h"
#include "ReceiverNormal.h"
#include "ReceiverVertex.h"
#include "ShadowVisibility.h"
#include "SoftShadowVisibility.h"
// Keep the allocation fixed across scene changes.
constexpr UINT sizePx = 4096;
// Optional one-launch diagnostic. Only write when the selected profile changes.
void traceCoverage(int scene,float width) {
    static const bool trace=GetEnvironmentVariableW(L"LU_TRACE_SHADOW_DISTANCE",nullptr,0)>0;
    static int last=-2;
    if (!trace || last==scene) return;
    last=scene;
    FILE* file=nullptr;
    wchar_t path[MAX_PATH]{};
    if (!logsPath(path,settingsPath(path))) return;
    wcscat_s(path,L"LU-ShadowDistance.txt");
    if (!_wfopen_s(&file,path,L"a")) {
        fprintf(file,"%lu %s %.0f\n",GetCurrentProcessId(),
            scene==1 ? "frontend" : scene==0 ? "gameplay" : "fallback",width);
        fclose(file);
    }
}

HRESULT allocateMap(IDirect3DDevice9* d, TextureTarget& map, TextureTarget& color) {
    if (map.surface) return S_OK;
    constexpr auto intz = static_cast<D3DFORMAT>(MAKEFOURCC('I','N','T','Z'));
    IDirect3DTexture9* texture = nullptr;
    auto hr = d->lpVtbl->CreateTexture(d,sizePx,sizePx,1,D3DUSAGE_DEPTHSTENCIL,intz,D3DPOOL_DEFAULT,&texture,nullptr);
    if (FAILED(hr)) return hr;
    Com<IDirect3DTexture9> hold(texture);
    IDirect3DSurface9* surface = nullptr;
    if (FAILED(hr=create_texture_target(d,sizePx,sizePx,color)) ||
        FAILED(hr=texture->lpVtbl->GetSurfaceLevel(texture,0,&surface))) return hr;
    map.surface.reset(surface);
    map.texture=std::move(hold);
    return S_OK;
}
}

// The camera replay has already captured material state and the fullscreen
// pass has set the point sampler, RGB write mask and disabled depth writes.
HRESULT ShadowPass::blendReceivers(const LightingFrame& frame,const float* constants) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    auto* api=d->lpVtbl;
    HRESULT hr;
    if (FAILED(hr=api->SetRenderTarget(d,0,color)) ||
        FAILED(hr=api->SetDepthStencilSurface(d,depth)) ||
        FAILED(hr=api->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(shadowMask.texture.get()))) ||
        FAILED(hr=api->SetPixelShaderConstantF(d,1,constants,5))) return hr;
    for (auto [key,value] : {std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZFUNC,DWORD(D3DCMP_EQUAL)},
         {D3DRS_ALPHABLENDENABLE,1u},{D3DRS_BLENDOP,DWORD(D3DBLENDOP_REVSUBTRACT)},
         {D3DRS_DESTBLEND,DWORD(D3DBLEND_INVSRCALPHA)}})
        if (FAILED(hr=api->SetRenderState(d,key,value))) return hr;
    // Only the first equal-depth fragment per sample may blend. Stencil
    // starts at zero on the private MSAA surface and depth writes stay off.
    if (stencilAvailable) {
        for (auto [key,value] : {std::pair{D3DRS_STENCILENABLE,1u},
             {D3DRS_TWOSIDEDSTENCILMODE,0u},{D3DRS_STENCILMASK,1u},{D3DRS_STENCILWRITEMASK,1u},
             {D3DRS_STENCILREF,0u},{D3DRS_STENCILFUNC,DWORD(D3DCMP_EQUAL)},
             {D3DRS_STENCILFAIL,DWORD(D3DSTENCILOP_KEEP)},{D3DRS_STENCILZFAIL,DWORD(D3DSTENCILOP_KEEP)},
             {D3DRS_STENCILPASS,DWORD(D3DSTENCILOP_INVERT)}})
            if (FAILED(hr=api->SetRenderState(d,key,value))) return hr;
    }
    const ReplayState* prev=nullptr;
    for (size_t i=0;i<states.size();++i) {
        auto& state=states[i];
        const auto& m=*state.material;
        if (!m.receiver && !state.cutout) continue;
        state.rim=Rim::none;
        state.shader=receiverShaders[m.emission==Emission::unlitTexture ? 5 :
                                     m.emission==Emission::unlitColor ? 4 : state.cutout ? 3 :
                                     m.emission==Emission::vertex ? 2 : m.world_normal ? 1 : 0].get();
        state.values[std::size(ReplayState::keys)-1]=D3DCMP_EQUAL;
        if (FAILED(hr=state.apply(d,prev))) break;
        const auto& g=draws[i];
        if (FAILED(hr=api->DrawIndexedPrimitive(d,g.type,g.base,g.min_vertex,g.vertex_count,
                                               g.start_index,g.primitives))) break;
        prev=&state;
    }
    if (stencilAvailable) {
        // Restore even after a partial replay. The last draw may be scissored.
        if (FAILED(api->SetRenderState(d,D3DRS_SCISSORTESTENABLE,FALSE)) ||
            FAILED(api->Clear(d,0,nullptr,D3DCLEAR_STENCIL,0,1,0))) return E_FAIL;
    }
    return hr;
}

// Runs inside the camera replay's state block. Keep LU's skinning and placement,
// substituting only the final projection constants on the shadow draw.
HRESULT ShadowPass::render(const LightingFrame& frame,IDirect3DPixelShader9* coverageShader,bool multisampled) {
    auto& [d,color,depth,geometry,t,effects,selection]=frame;
    const bool isolated=selection.mode==RenderView::shadow;
    auto& states=geometry.states;
    const auto& draws=geometry.draws;
    const auto& view=geometry.view;
    const auto& projection=geometry.projection;
    const auto& width=geometry.width;
    const auto& height=geometry.height;
    using namespace DirectX;
    auto* api=d->lpVtbl;
    XMVECTOR sun=XMVectorZero();
    bool found=false;
    const bool anySelected=std::any_of(states.begin(),states.end(),[](const ReplayState& s){return s.selected;});
    // Prefer the character or item sun even when scenery is submitted first.
    for (const auto& state : states) {
        const auto& m=*state.material;
        if (state.cutout || m.light<0 || (found && m.caster==Caster::other)) continue;
        auto light=XMVectorSet(state.vertex[4*m.light],state.vertex[4*m.light+1],state.vertex[4*m.light+2],0);
        float len=XMVectorGetX(XMVector3Length(light));
        if (!(len>0 && std::isfinite(len))) continue;
        sun=XMVector3Normalize(light);
        found=true;
        if (m.caster!=Caster::other) break;
    }
    if (!found) return S_FALSE;
    report.found=true;
    report.sun[0]=XMVectorGetX(sun);
    report.sun[1]=XMVectorGetY(sun);
    report.sun[2]=XMVectorGetZ(sun);
    HRESULT hr;
    auto& shader=effects.shadows.pcss ? softShadowShader : shadowShader;
    auto* program=effects.shadows.pcss ? SoftShadowVisibility : ShadowVisibility;
    if (!shader && FAILED(hr=create_pixel_shader(d,reinterpret_cast<const DWORD*>(program),shader))) return hr;
    if (FAILED(hr=allocateMap(d,shadowMap,shadowColor))) return hr;

    XMFLOAT4X4 v;
    std::memcpy(&v,&view,sizeof v);
    auto camera=XMMatrixInverse(nullptr,XMLoadFloat4x4(&v));
    auto forward=camera.r[2];
    auto up=std::abs(XMVectorGetY(sun))>.99f ? XMVectorSet(0,0,1,0) : XMVectorSet(0,1,0,0);
    auto basis=XMMatrixLookToLH(XMVectorZero(),XMVectorNegate(sun),up);
    // Snap the world-space center to the light's texel grid, then work
    // relative to the eye to avoid cancellation at large world coordinates.
    const int scene=frontendActive();
    const float extent=effects.shadows.coverage(scene);
    const float range=2.f*extent;
    traceCoverage(scene,extent);
    float step=extent/sizePx;
    auto eye=XMVector3TransformCoord(camera.r[3],basis);
    auto center=XMVectorAdd(eye,XMVectorScale(XMVector3TransformNormal(forward,basis),extent*.25f));
    auto snapped=XMVectorScale(XMVectorRound(XMVectorScale(center,1.f/step)),step);
    camera.r[3]=XMVectorSet(0,0,0,1);
    auto lightView=camera*basis*XMMatrixTranslationFromVector(XMVectorSubtract(eye,snapped))*
        XMMatrixOrthographicLH(extent,extent,-range*.5f,range*.5f);
    XMFLOAT4X4 rows;
    XMStoreFloat4x4(&rows,lightView);
    std::memcpy(&report.viewToShadow,&rows,sizeof rows);
    Mailboxes mailboxes{geometry,report.viewToShadow,{}};
    mailboxes.collect(effects.shadows.groups);
    if (!anySelected && mailboxes.draws.empty()) return S_FALSE;
    // Recover affine view coordinates from clip x, y, w. Inverting the
    // perspective depth row loses precision for large distant triangles.
    auto unproject=XMMatrixSet(1/projection._11,0,0,0, 0,1/projection._22,0,0,
                               0,0,0,0, 0,0,1,0);
    if (FAILED(hr=api->SetDepthStencilSurface(d,nullptr)) ||
        FAILED(hr=api->SetRenderTarget(d,0,shadowColor.surface.get())) ||
        FAILED(hr=api->SetDepthStencilSurface(d,shadowMap.surface.get())) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_SCISSORTESTENABLE,FALSE)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_COLORWRITEENABLE,0)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_CULLMODE,D3DCULL_NONE)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_ZFUNC,D3DCMP_LESSEQUAL)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_DEPTHBIAS,0)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_SLOPESCALEDEPTHBIAS,std::bit_cast<DWORD>(.35f))) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_CLIPPING,TRUE)) ||
        FAILED(hr=api->SetRenderState(d,D3DRS_FILLMODE,D3DFILL_SOLID)) ||
        FAILED(hr=api->SetPixelShader(d,coverageShader)) ||
        FAILED(hr=api->Clear(d,0,nullptr,D3DCLEAR_ZBUFFER,0,1,0))) return hr;
    for (size_t i=0;i<states.size();++i) {
        const auto& s=states[i];
        if (!s.selected) continue;
        const auto& g=draws[i];
        auto reg=s.material->clip;
        XMFLOAT4X4 bound;
        std::memcpy(&bound,s.vertex+4*reg,sizeof bound);
        auto modelView=XMMatrixTranspose(XMLoadFloat4x4(&bound))*unproject;
        modelView.r[3]=XMVectorSetW(modelView.r[3],1);
        auto matrix=modelView*lightView;
        XMStoreFloat4x4(&bound,XMMatrixTranspose(matrix));
        if (FAILED(hr=api->SetVertexDeclaration(d,s.decl.get())) ||
            FAILED(hr=api->SetStreamSource(d,0,s.vb.get(),s.offset,s.stride)) ||
            FAILED(hr=api->SetIndices(d,s.ib.get())) ||
            FAILED(hr=api->SetVertexShader(d,s.vs.get())) ||
            FAILED(hr=api->SetVertexShaderConstantF(d,0,s.vertex,70)) ||
            FAILED(hr=api->SetVertexShaderConstantF(d,reg,&bound._11,4)) ||
            FAILED(hr=api->DrawIndexedPrimitive(d,g.type,g.base,g.min_vertex,g.vertex_count,g.start_index,g.primitives))) return hr;
    }
    mailboxes.submit(d,*this);
    float settings[32]{};
    report.mapDrawn=true;
    std::memcpy(settings,&rows,sizeof rows);
    settings[16]=projection._33;
    settings[17]=projection._43;
    settings[18]=1/projection._11;
    settings[19]=1/projection._22;
    settings[20]=1.f/sizePx;
    settings[21]=step/range;
    settings[22]=isolated ? 1.f : 0.f;
    settings[23]=.50f;
    settings[24]=1.f/width;
    settings[25]=1.f/height;
    settings[26]=multisampled ? .5f : 0.f;
    settings[27]=step; // world units per shadow texel
    settings[28]=effects.shadows.receiverPlane ? 1.f : 0.f;
    IDirect3DTexture9* extra[]{shadowMap.texture.get()};
    if (multisampled && !isolated) {
        const BYTE* programs[]{ReceiverPlain,ReceiverNormal,ReceiverVertex,ReceiverCutout,ReceiverUnlit,ReceiverUnlitTexture};
        static_assert(std::size(programs)==std::tuple_size_v<decltype(receiverShaders)>);
        bool ready=shadowMask.surface || SUCCEEDED(create_texture_target(d,width,height,shadowMask));
        for (size_t i=0;ready && i<receiverShaders.size();++i)
            ready=receiverShaders[i] || SUCCEEDED(create_pixel_shader(d,
                reinterpret_cast<const DWORD*>(programs[i]),receiverShaders[i]));
        if (ready) {
            settings[29]=1;
            hr=draw_pixel_pass(d,shadowMask.surface.get(),width,height,shader.get(),t.depth.texture.get(),
                               D3DTEXF_POINT,settings,t.coverage.texture.get(),false,extra);
            if (FAILED(hr)) return hr;
            XMFLOAT3 light;
            XMStoreFloat3(&light,XMVector3TransformNormal(sun,XMLoadFloat4x4(&v)));
            float constants[]{settings[24],settings[25],settings[18],settings[19],
                              light.x,light.y,light.z,settings[23],
                              v._11,v._21,v._31,0, v._12,v._22,v._32,0, v._13,v._23,v._33,0};
            return blendReceivers(frame,constants);
        }
    }
    return draw_pixel_pass(d,color,width,height,shader.get(),t.depth.texture.get(),
        D3DTEXF_POINT,settings,t.coverage.texture.get(),false,extra,false,nullptr,isolated ? nullptr : depth);
}
} // namespace lu
