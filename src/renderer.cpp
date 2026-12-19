#include "renderer.h"
#include "probe_cube.h"
#include "bloom.h"
#include "camera.h"
#include "draw_trace.h"
#include "hotkeys.h"
#include "fullscreen.h"
#include "lighting.h"
#include "shader_cache.h"
#include <cstring>

namespace lu {
#ifdef LU_PROBE_BAKER
namespace face {
bool awaitingSky();
void bakeScene(IDirect3DDevice9*,IDirect3DSurface9*);
}
#endif
struct Renderer {
    ViewSelection view;
    bool showEmission=false, lightingDone=false;
    Bloom bloom;
    Camera camera;
    std::unique_ptr<Lighting> lighting;
    ShaderCache<IDirect3DPixelShader9> pixels;
    ShaderCache<IDirect3DVertexShader9> vertices;
    DrawTrace trace;
    Com<IDirect3DSurface9> scene, depth;
    std::string_view pixel;
    // Texture contents can change in place. Cache verified bytes, never a COM address.
    std::unique_ptr<BYTE[]> circleBlocks;

    bool needsLightingDraws() const {
        if (lightingDone || !lighting || showEmission) return false;
        const auto& effects=lighting->settings;
        return view.mode!=RenderView::skipGtao || effects.shadows.enabled || effects.ssr.active() ||
               effects.specular.enabled || effects.lights.enabled;
    }

    // Lighting can finish before transparency while bloom keeps the scene open.
    bool pending() const {
#ifdef LU_PROBE_BAKER
        // A sky-only view may have no opaque geometry in the replay queue.
        // Preserve its color before LU clears depth for the interface.
        if (face::awaitingSky()) return true;
#endif
        return lightingDone || camera.pending || bloom.pending() || (lighting && lighting->geometry.pending(view.mode==RenderView::casters));
    }
};

Renderer* create_renderer(const Settings& defaults) noexcept {
    auto* renderer=new (std::nothrow) Renderer;
    if (renderer) {
        renderer->bloom.settings=defaults.bloom;
        renderer->camera.settings=defaults.camera;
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
    frame->camera.pending=false;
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
    ++frame->camera.frameIndex;
    frame->bloom.present();
    if (frame->lighting) frame->lighting->present();
}

void begin_scene(Renderer* frame, IDirect3DDevice9* d, const Msaa& aa,
                 const Controls& controls) {
    // Hidden equipment can still expose transforms in character select.
    const bool checkFrontend=controls.lighting.ssr.environment || controls.lighting.lights.enabled ||
        controls.view.mode==RenderView::lights || controls.view.mode==RenderView::environment;
    const bool frontend=checkFrontend && frontendActive()==1;
    auto scene=controls.forScene(frontend);

    auto* api=d->lpVtbl;
    IDirect3DSurface9* rt=nullptr;
    if (FAILED(api->GetRenderTarget(d,0,&rt)) || !rt) return;
    Com<IDirect3DSurface9> target(rt);
    D3DSURFACE_DESC desc{};
    if (FAILED(rt->lpVtbl->GetDesc(rt,&desc))) return;
    IDirect3DSurface9* depth = nullptr;
    if (FAILED(api->GetDepthStencilSurface(d, &depth)) || !depth) return;
    frame->depth.reset(depth);
    if (scene.effects.ssr.environment) {
        D3DSURFACE_DESC ds{};
        if (!frame->lighting ||
            desc.Format!=D3DFMT_X8R8G8B8 || FAILED(depth->lpVtbl->GetDesc(depth,&ds)) ||
            ds.Format!=D3DFMT_D24S8 || ds.Width!=desc.Width || ds.Height!=desc.Height ||
            ds.MultiSampleType!=desc.MultiSampleType || !frame->lighting->reflections.prepareEnvironment(d)) {
            auto fallback=controls;
            if (fallback.view.mode==RenderView::environment) fallback.view={};
            fallback.lighting.ssr.environment=false;
            scene=fallback.forScene(frontend);
        }
    }
    const auto mode=scene.view.mode;
    if (frame->lighting) {
        auto& lighting=*frame->lighting;
        // The full scene clear above established zero stencil. Only borrow
        // our own multisampled D24S8 while that invariant still holds.
        lighting.shadow.stencilAvailable = depth==aa.depth.get() && mode!=RenderView::shadow;
        lighting.settings=scene.effects;
        const auto& effects=lighting.settings;
        auto& geometry=lighting.geometry;
        geometry.width=desc.Width;
        geometry.height=desc.Height;
        geometry.catalog=effects.shadows.catalog;
        geometry.options={
            .rim=mode==RenderView::normal || mode==RenderView::fresnel,
            .specular=effects.specular.enabled || mode==RenderView::specular,
            .reflections=effects.ssr.active(),
            .lights=effects.lights.enabled,
            .casters=effects.shadows.enabled || mode==RenderView::casters,
            .characterProbes=effects.ssr.environment && effects.ssr.charactersOnly
        };
    }
    frame->view=scene.view;
    frame->showEmission = controls.showEmission;
    frame->scene = std::move(target);
}

// Submit the queued draws while the original depth and color pair is still bound.
void before_clear(Renderer* frame, IDirect3DDevice9* d, DWORD flags) {
    if (frame && frame->lighting && (flags & D3DCLEAR_STENCIL)) frame->lighting->shadow.stencilAvailable=false;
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
    frame->lighting->shadow.report={};
    HRESULT replay=E_PENDING;
    if (frame->lighting->geometry.pending(frame->view.mode==RenderView::casters) && !frame->showEmission)
        replay=frame->lighting->render(d,frame->scene.get(),frame->depth.get(),frame->view);
    if (frame->trace.sampling) frame->trace.shadowPass(*frame->lighting,frame->view.mode,replay);
    frame->lightingDone=true;
    if (SUCCEEDED(replay) && !frame->lighting->geometry.draws.empty()) probe::visible=true;
    frame->lighting->geometry.clear();
}

void finish_scene(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene) return;
    finish_lighting(frame,d);
#ifdef LU_PROBE_BAKER
    face::bakeScene(d,frame->scene.get());
#endif
    frame->bloom.finish(d,frame->scene.get(),frame->showEmission);
    if (frame->camera.pending) {
        const auto status=frame->camera.render(d,frame->scene.get(),frame->depth.get());
        trace_target(frame,d,SUCCEEDED(status) ? "camera" : "camera-failed",0,frame->scene.get(),DWORD(status),0,0,0);
    }
    cancel_scene(frame);
}

// Match the original minifig/dropshadow.dds base mip exactly, excluding
// the two UI variants. Unreadable or changed data stays visible.
bool circle_shadow(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene || frame->showEmission || diagnostic(frame->view.mode)) return false;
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
    bool cached=bool(frame->circleBlocks);
    if (lock.Pitch>=pitch) {
        for (int y=0;y<32;++y) {
            const auto* row=static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch;
            if (cached) {
                if (std::memcmp(frame->circleBlocks.get()+y*pitch,row,pitch)) {
                    cached=false;
                    break;
                }
            } else std::memcpy(blocks+y*pitch,row,pitch);
        }
    }
    if (FAILED(texture->lpVtbl->UnlockRect(texture,0)) || lock.Pitch<pitch) return false;
    if (frame->circleBlocks) return cached;
    constexpr BYTE stock[]{0xf4,0x69,0xf7,0x85,0x8d,0xde,0x68,0x21,0xce,0x9b,0xcb,0x8d,0x89,0x38,0xed,0xad,
                           0x17,0x53,0xb3,0xee,0x8e,0x2f,0xbc,0x64,0x5d,0x49,0x97,0x9e,0x1c,0x61,0xd1,0x0f};
    BYTE digest[32]{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,blocks,sizeof blocks,digest,sizeof digest)<0 ||
        std::memcmp(stock,digest,sizeof digest)) return false;
    frame->circleBlocks.reset(new (std::nothrow) BYTE[sizeof blocks]);
    if (frame->circleBlocks) std::memcpy(frame->circleBlocks.get(),blocks,sizeof blocks);
    return true;
}

void before_draw(Renderer* frame, IDirect3DDevice9* d) {
    if (!frame || !frame->scene) return;
    IDirect3DPixelShader9* ps = nullptr;
    auto* api = d->lpVtbl;
    // Query actual state, including changes made via state blocks.
    if (!frame->lightingDone && frame->lighting && frame->lighting->settings.shadows.enabled && frame->lighting->shadow.stencilAvailable) {
        DWORD enabled=0;
        if (FAILED(api->GetRenderState(d,D3DRS_STENCILENABLE,&enabled)) || enabled)
            frame->lighting->shadow.stencilAvailable=false;
    }
    frame->pixel = {};
    if (SUCCEEDED(api->GetPixelShader(d, &ps))) {
        try { frame->pixel = frame->pixels.identify(ps); }
        catch (const std::bad_alloc&) { cancel_scene(frame); return; }
    }
    // Publish before projected/UI passes or a transition to a depth-free overlay.
    DWORD z = 0;
    const bool camera=frame->camera.settings.active() && !frame->showEmission && !diagnostic(frame->view.mode);
    const bool pending=frame->pending();
    const bool depthKnown=(camera || pending) && SUCCEEDED(api->GetRenderState(d,D3DRS_ZENABLE,&z));
    if (frame->pixel == "c94b7f6336c3c9e78592bd277d8d9e7504d3567525121c2fb4be40adacfa76d8" ||
        frame->pixel == "4bf679d59a2643f7cef972ab6aa856008edf3dfcb2ae10420d265d2436004d48" ||
        (pending && depthKnown && !z)) {
        finish_scene(frame, d);
        return;
    }
    if (camera && depthKnown && z) frame->camera.pending=true;
    // The blended sky can precede more opaque geometry. Other depth-tested
    // blends without depth writes start LU's transparent pass. Leave isolated
    // diagnostics at scene end so the particles cannot obscure their output.
    constexpr std::string_view sky="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777";
    DWORD blend=0,write=0;
    if (z==D3DZB_TRUE && !frame->lightingDone && frame->lighting && frame->lighting->geometry.pending() &&
        !frame->showEmission && !diagnostic(frame->view.mode) && frame->pixel!=sky &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ALPHABLENDENABLE,&blend)) && blend &&
        SUCCEEDED(api->GetRenderState(d,D3DRS_ZWRITEENABLE,&write)) && !write)
        finish_lighting(frame,d);
}

bool replace_blur(Renderer* frame, IDirect3DDevice9* d, float scale) try {
    // The world scene has already closed by the time LU composites the background.
    if (frame->scene || frame->showEmission || diagnostic(frame->view.mode)) return false;
    IDirect3DPixelShader9* ps=nullptr;
    if (FAILED(d->lpVtbl->GetPixelShader(d,&ps)) || !nativeBlur(frame->pixels.identify(ps))) return false;
    IDirect3DVertexShader9* vs=nullptr;
    if (FAILED(d->lpVtbl->GetVertexShader(d,&vs)) ||
        frame->vertices.identify(vs)!="67e13cb8b6df7a5656a169bc0d52f0ac82bb8a9b1c7edd9a2aeadbd9120b1b2b") return false;
    float radius=0;
    const bool drawn=frame->camera.drawBokeh(d,scale,radius);
    trace_target(frame,d,drawn ? "bokeh" : "native-blur",0,nullptr,0,0,radius);
    return drawn;
} catch (const std::bad_alloc&) { return false; }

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
    if (frame->bloom.settings.enabled && !diagnostic(frame->view.mode) &&
        !frame->bloom.record(d,frame->pixel,vertex,frame->vertices,{{},type,base,min,vertices,start,count}))
        cancel_scene(frame);
} catch (const std::bad_alloc&) { cancel_scene(frame); }
} // namespace lu
