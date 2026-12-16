#include "renderer.h"
#include "bloom.h"
#include "draw_trace.h"
#include "hotkeys.h"
#include "lighting.h"
#include "shader_cache.h"
#include <cstring>

namespace lu {
struct Renderer {
    AoView aoView = AoView::normal;
    bool bloomEnabled=false, showEmission=false, lightingDone=false;
    Bloom bloom;
    std::unique_ptr<Lighting> lighting;
    ShaderCache<IDirect3DPixelShader9> pixels;
    ShaderCache<IDirect3DVertexShader9> vertices;
    DrawTrace trace;
    Com<IDirect3DSurface9> scene, depth;
    std::string_view pixel;

    bool needsLightingDraws() const {
        if (lightingDone || !lighting || showEmission) return false;
        const auto& effects=lighting->shadowSettings;
        return aoView!=AoView::bypass || lighting->shadows || effects.ssr.enabled ||
               effects.specular.enabled || effects.lights.enabled;
    }

    // Lighting can finish before transparency while bloom keeps the scene open.
    bool pending() const {
        return lightingDone || bloom.pending() || (lighting && lighting->geometry.pending(aoView==AoView::casters));
    }
};

Renderer* create_renderer(const Settings& defaults) noexcept {
    auto* renderer=new (std::nothrow) Renderer;
    if (renderer) {
        renderer->bloomEnabled=defaults.bloom;
        if (defaults.needsReplay()) renderer->lighting.reset(new (std::nothrow) Lighting);
    }
    return renderer;
}
void destroy_renderer(Renderer* frame) { delete frame; }

void cancel_scene(Renderer* frame) {
    if (!frame) return;
    frame->scene.reset();
    frame->depth.reset();
    frame->lightingDone=false;
    frame->bloom.clear();
    if (frame->lighting) frame->lighting->geometry.clear();
}

void stop_trace(Renderer* frame) {
    if (frame) frame->trace.stop();
}

void start_trace(Renderer* frame,const wchar_t* dir) {
    if (frame) frame->trace.begin(dir);
}

void trace_target(Renderer* frame,IDirect3DDevice9* d,const char* event,DWORD slot,IDirect3DSurface9* surface,
                  DWORD flags,DWORD rects,float z,DWORD stencil) try {
    if (frame && frame->trace.sampling) frame->trace.target(d,event,slot,surface,flags,rects,z,stencil);
} catch (const std::bad_alloc&) { frame->trace.stop(); }

void trace_draw(Renderer* frame,IDirect3DDevice9* d,const char* kind,D3DPRIMITIVETYPE type,INT base,
                UINT min,UINT vertices,UINT first,UINT count,UINT stride) try {
    if (!frame->trace.sampling) return;
    IDirect3DPixelShader9* ps=nullptr;
    IDirect3DVertexShader9* vs=nullptr;
    std::string_view pixel,vertex;
    if (SUCCEEDED(d->lpVtbl->GetPixelShader(d,&ps))) pixel=frame->pixels.identify(ps);
    if (SUCCEEDED(d->lpVtbl->GetVertexShader(d,&vs))) vertex=frame->vertices.identify(vs);
    frame->trace.record(d,bool(frame->scene),kind,type,base,min,vertices,first,count,stride,pixel,vertex);
} catch (const std::bad_alloc&) { frame->trace.stop(); }

void present_frame(Renderer* frame,IDirect3DDevice9* device) {
    if (!frame) return;
    cancel_scene(frame);
    frame->trace.present(device);
    frame->bloom.present();
    if (frame->lighting && frame->lighting->t.coverage.surface && ++frame->lighting->idle_frames >= 120)
        frame->lighting->t = {};
}

void begin_scene(Renderer* frame, IDirect3DDevice9* d, const Msaa& aa,
                 const Settings& defaults, const Controls& controls) {
    auto shadows=controls.shadows;
    auto aoView=controls.aoView;
    // Hidden equipment can still expose transforms in character select.
    if (shadows.lights.active() && frontendActive()==1) {
        shadows.lights={};
        if (aoView==AoView::lights) aoView=AoView::normal;
    }
    if (!defaults.gtao && aoView==AoView::normal) aoView=AoView::bypass;
    const float bleed=controls.bleedEnabled || aoView==AoView::bounce ? defaults.bleed : 0.f;
    auto* api=d->lpVtbl;
    IDirect3DSurface9* rt=nullptr;
    if (FAILED(api->GetRenderTarget(d,0,&rt)) || !rt) return;
    Com<IDirect3DSurface9> target(rt);
    D3DSURFACE_DESC desc{};
    if (FAILED(rt->lpVtbl->GetDesc(rt,&desc))) return;
    IDirect3DSurface9* depth = nullptr;
    if (FAILED(api->GetDepthStencilSurface(d, &depth)) || !depth) return;
    frame->depth.reset(depth);
    if (frame->lighting) {
        auto& lighting=*frame->lighting;
        // The full scene clear above established zero stencil. Only borrow
        // our own multisampled D24S8 while that invariant still holds.
        lighting.stencilAvailable = depth==aa.depth.get() && aoView!=AoView::shadow;
        lighting.bleed = bleed;
        lighting.aoStrength = defaults.aoStrength;
        lighting.shadowSettings = shadows;
        auto& lights=lighting.shadowSettings.lights;
        if (aoView!=AoView::lights) lights.debug=0;
        if (diagnostic(aoView)) lights.enabled=false;
        if (aoView!=AoView::reflection) lighting.shadowSettings.ssr.debug=0;
        if (diagnostic(aoView)) lighting.shadowSettings.ssr.enabled=false;
        lighting.shadowSettings.specular.debug=aoView==AoView::specular;
        lighting.shadows = !controls.showEmission &&
            (aoView==AoView::shadow || (shadows.enabled && (!diagnostic(aoView) || aoView==AoView::bounce)));
        auto& geometry=lighting.geometry;
        geometry.width=desc.Width;
        geometry.height=desc.Height;
        geometry.catalog=shadows.catalog;
        const auto& effects=lighting.shadowSettings;
        geometry.options={
            .rim=aoView==AoView::normal || aoView==AoView::fresnel,
            .specular=effects.specular.enabled || effects.specular.debug,
            .reflections=effects.ssr.enabled || effects.ssr.debug,
            .lights=effects.lights.active(),
            .casters=lighting.shadows || aoView==AoView::casters
        };
    }
    frame->aoView = aoView;
    frame->showEmission = controls.showEmission;
    frame->scene = std::move(target);
}

// Submit the queued draws while the original depth and color pair is still bound.
void before_clear(Renderer* frame, IDirect3DDevice9* d, DWORD flags) {
    if (frame && frame->lighting && (flags & D3DCLEAR_STENCIL)) frame->lighting->stencilAvailable=false;
    if (frame && (frame->showEmission || frame->pending()) && (flags & D3DCLEAR_ZBUFFER) && !(flags & D3DCLEAR_TARGET)) {
        finish_scene(frame, d);
    }
}

void change_target(Renderer* frame, IDirect3DDevice9* d, DWORD slot, IDirect3DSurface9* surface) {
    if (frame && frame->scene && (slot ? surface != nullptr : surface != frame->scene.get())) {
        finish_scene(frame, d);
    }
}

void change_depth(Renderer* frame, IDirect3DDevice9* d, IDirect3DSurface9* surface) {
    if (frame && frame->scene && surface != frame->depth.get()) {
        finish_scene(frame, d);
    }
}

void touch_surface(Renderer* frame, IDirect3DDevice9* d, const Msaa& aa, IDirect3DSurface9* surface) {
    if (frame && frame->scene && surface && (surface == aa.stock_color.get() ||
        surface == frame->scene.get() || surface == frame->depth.get())) {
        finish_scene(frame, d);
    }
}

static void finish_lighting(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame->lighting || frame->lightingDone) return;
    frame->lighting->report={};
    HRESULT replay=E_PENDING;
    if (frame->lighting->geometry.pending(frame->aoView==AoView::casters) && !frame->showEmission)
        replay=frame->lighting->render(d,frame->scene.get(),frame->depth.get(),frame->aoView);
    if (frame->trace.sampling) frame->trace.shadowPass(*frame->lighting,frame->aoView,replay);
    frame->lightingDone=true;
    frame->lighting->geometry.clear();
}

void finish_scene(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene) return;
    finish_lighting(frame,d);
    frame->bloom.finish(d,frame->scene.get(),frame->showEmission);
    cancel_scene(frame);
}

// Match the original minifig/dropshadow.dds base mip exactly, excluding
// the two UI variants. Unreadable or changed data stays visible.
bool circle_shadow(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene || frame->showEmission || diagnostic(frame->aoView)) return false;
    auto* api=d->lpVtbl;
    for (auto [key,expected] : {std::pair{D3DRS_ALPHABLENDENABLE,1u},{D3DRS_ZENABLE,1u},
                               {D3DRS_ZWRITEENABLE,0u},{D3DRS_STENCILENABLE,0u}}) {
        DWORD value=0;
        if (FAILED(api->GetRenderState(d,key,&value)) || value!=expected) return false;
    }
    IDirect3DBaseTexture9* bound=nullptr;
    if (FAILED(api->GetTexture(d,0,&bound)) || !bound) return false;
    Com<IDirect3DBaseTexture9> ref(bound);
    if (bound->lpVtbl->GetType(bound)!=D3DRTYPE_TEXTURE) return false;
    auto* texture=reinterpret_cast<IDirect3DTexture9*>(bound);
    D3DSURFACE_DESC desc{};
    if (FAILED(texture->lpVtbl->GetLevelDesc(texture,0,&desc)) || desc.Width!=128 || desc.Height!=128 ||
        desc.Format!=D3DFMT_DXT3 || desc.Usage & (D3DUSAGE_DYNAMIC|D3DUSAGE_RENDERTARGET)) return false;
    D3DLOCKED_RECT lock{};
    if (FAILED(texture->lpVtbl->LockRect(texture,0,&lock,nullptr,D3DLOCK_READONLY))) return false;
    constexpr int pitch=32*16;
    BYTE blocks[32*pitch];
    if (lock.Pitch>=pitch)
        for (int y=0;y<32;++y)
            std::memcpy(blocks+y*pitch,static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch,pitch);
    if (FAILED(texture->lpVtbl->UnlockRect(texture,0)) || lock.Pitch<pitch) return false;
    constexpr BYTE stock[]{0xf4,0x69,0xf7,0x85,0x8d,0xde,0x68,0x21,0xce,0x9b,0xcb,0x8d,0x89,0x38,0xed,0xad,
                           0x17,0x53,0xb3,0xee,0x8e,0x2f,0xbc,0x64,0x5d,0x49,0x97,0x9e,0x1c,0x61,0xd1,0x0f};
    BYTE digest[32]{};
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,blocks,sizeof blocks,digest,sizeof digest)>=0 &&
           std::memcmp(stock,digest,sizeof digest)==0;
}

void before_draw(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene) return;
    IDirect3DPixelShader9* ps = nullptr;
    auto* api = d->lpVtbl;
    // Query actual state, including changes made via state blocks.
    if (!frame->lightingDone && frame->lighting && frame->lighting->shadows && frame->lighting->stencilAvailable) {
        DWORD enabled=0;
        if (FAILED(api->GetRenderState(d,D3DRS_STENCILENABLE,&enabled)) || enabled)
            frame->lighting->stencilAvailable=false;
    }
    frame->pixel = {};
    if (SUCCEEDED(api->GetPixelShader(d, &ps))) {
        try { frame->pixel = frame->pixels.identify(ps); }
        catch (const std::bad_alloc&) { cancel_scene(frame); return; }
    }
    // Publish before projected/UI passes or a transition to a depth-free overlay.
    DWORD z = 0;
    if (frame->pixel == "c94b7f6336c3c9e78592bd277d8d9e7504d3567525121c2fb4be40adacfa76d8" ||
        frame->pixel == "4bf679d59a2643f7cef972ab6aa856008edf3dfcb2ae10420d265d2436004d48" ||
        (frame->pending() && SUCCEEDED(api->GetRenderState(d, D3DRS_ZENABLE, &z)) && !z)) {
        finish_scene(frame, d);
        return;
    }
    // The blended sky can precede more opaque geometry. Other depth-tested
    // blends without depth writes start LU's transparent pass. Leave isolated
    // diagnostics at scene end so the particles cannot obscure their output.
    constexpr std::string_view sky="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777";
    DWORD blend=0,write=0;
    if (z==D3DZB_TRUE && !frame->lightingDone && frame->lighting && frame->lighting->geometry.pending() &&
        !frame->showEmission && !diagnostic(frame->aoView) && frame->pixel!=sky &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ALPHABLENDENABLE,&blend)) && blend &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ZWRITEENABLE,&write)) && !write)
        finish_lighting(frame,d);
}

void record_indexed(Renderer* frame, IDirect3DDevice9* d, D3DPRIMITIVETYPE type, INT base, UINT min,
                    UINT vertices, UINT start, UINT count) try {
    if (!frame || !frame->scene || frame->pixel.empty() || !count ||
        (type != D3DPT_TRIANGLELIST && type != D3DPT_TRIANGLESTRIP)) return;
    std::string_view vertex;
    if (frame->needsLightingDraws()) {
        IDirect3DVertexShader9* vs = nullptr;
        if (SUCCEEDED(d->lpVtbl->GetVertexShader(d,&vs))) {
            vertex = frame->vertices.identify(vs);
            frame->lighting->geometry.record(d,frame->pixel,vertex,{{},type,base,min,vertices,start,count});
        }
    }
    if (frame->bloomEnabled && !diagnostic(frame->aoView) &&
        !frame->bloom.record(d,frame->pixel,vertex,frame->vertices,{{},type,base,min,vertices,start,count}))
        cancel_scene(frame);
} catch (const std::bad_alloc&) { cancel_scene(frame); }
} // namespace lu
