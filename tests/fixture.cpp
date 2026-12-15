#include "msaa.h"
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include <cstring>
#include <string>

using lu::Com;

namespace {
void check(HRESULT status, const char* operation) {
    if (FAILED(status)) { std::fprintf(stderr, "%s: %08lX\n", operation, static_cast<unsigned long>(status)); std::exit(1); }
}
void require(bool value, const char* operation) {
    if (!value) { std::fprintf(stderr, "%s\n", operation); std::exit(1); }
}

// Exercise the production hash policy with the original rigid brick shader pair.
// CMake verifies the FXO digest. No game shader bytes are shipped with the mod.
void test_bloom(IDirect3DDevice9* d, const wchar_t* path, bool enabled, bool debug, const wchar_t* basic, bool ao, int mask, int bench) {
    auto* api = d->lpVtbl;
    FILE* file = nullptr;
    require(!_wfopen_s(&file, path, L"rb"), "open world effect");
    DWORD vertex[331]{}, pixel[311]{};
    require(!fseek(file, 116888, SEEK_SET) && fread(vertex, sizeof vertex, 1, file) == 1 &&
            !fseek(file, 129656, SEEK_SET) && fread(pixel, sizeof pixel, 1, file) == 1, "read brick shaders");
    DWORD superPixel[397]{};
    require(!fseek(file, 99132, SEEK_SET) && fread(superPixel, sizeof superPixel, 1, file) == 1, "read super brick");
    fclose(file);
    IDirect3DPixelShader9* superPS = nullptr;
    check(api->CreatePixelShader(d, superPixel, &superPS), "super brick PS");
    Com<IDirect3DPixelShader9> superRef(superPS);
    IDirect3DVertexShader9* vs = nullptr;
    IDirect3DPixelShader9* ps = nullptr;
    check(api->CreateVertexShader(d, vertex, &vs), "brick VS");
    check(api->CreatePixelShader(d, pixel, &ps), "brick PS");
    Com<IDirect3DVertexShader9> vref(vs);
    Com<IDirect3DPixelShader9> pref(ps);
    IDirect3DStateBlock9* original = nullptr;
    check(api->CreateStateBlock(d, D3DSBT_ALL, &original), "save fixture state");
    Com<IDirect3DStateBlock9> saved(original);
    IDirect3DSurface9* back = nullptr;
    check(api->GetBackBuffer(d, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back), "backbuffer");
    Com<IDirect3DSurface9> bref(back);
    D3DSURFACE_DESC desc{};
    check(back->lpVtbl->GetDesc(back, &desc), "size");
    float quad[][8]{
        {-.25f,-.25f,.5f,0,0,1,0,0}, {-.25f,.25f,.5f,0,0,1,0,1},
        {.25f,-.25f,.5f,0,0,1,1,0}, {.25f,.25f,.5f,0,0,1,1,1}
    };
    const WORD order[]{0,1,2,2,1,3};
    IDirect3DVertexBuffer9* vb = nullptr;
    IDirect3DIndexBuffer9* ib = nullptr;
    check(api->CreateVertexBuffer(d, sizeof quad, 0, 0, D3DPOOL_MANAGED, &vb, nullptr), "VB");
    check(api->CreateIndexBuffer(d, sizeof order, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib, nullptr), "IB");
    Com<IDirect3DVertexBuffer9> vbref(vb);
    Com<IDirect3DIndexBuffer9> ibref(ib);
    auto upload = [](auto* buffer, const auto& data) {
        void* bytes = nullptr;
        check(buffer->lpVtbl->Lock(buffer, 0, sizeof data, &bytes, 0), "lock");
        std::memcpy(bytes, data, sizeof data);
        check(buffer->lpVtbl->Unlock(buffer), "unlock");
    };
    // D3D9 pixel centers are integers. Align edges between pixels so the
    // strength comparison excludes the brightness gate on mixed MSAA edges.
    for (auto& point : quad) {
        point[0] -= 1.f / desc.Width;
        point[1] += 1.f / desc.Height;
    }
    upload(vb, quad);
    upload(ib, order);
    check(api->SetStreamSource(d, 0, vb, 0, sizeof quad[0]), "bind VB");
    check(api->SetIndices(d, ib), "bind IB");
    check(api->SetFVF(d, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1), "vertex layout");
    check(api->SetVertexShader(d, vs), "bind VS");
    check(api->SetPixelShader(d, ps), "bind PS");
    const float identity[]{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const float white[]{1,1,1,1}, red[]{1,0,0,1}, off[]{0,0,0,0};
    check(api->SetVertexShaderConstantF(d, 0, identity, 4), "projection");
    check(api->SetVertexShaderConstantF(d, 4, identity, 4), "world");
    check(api->SetVertexShaderConstantF(d, 13, white, 1), "scale");
    check(api->SetVertexShaderConstantF(d, 19, red, 1), "vertex pigment");
    check(api->SetPixelShaderConstantF(d, 4, white, 1), "fade");
    check(api->SetPixelShaderConstantF(d, 8, red, 1), "brick pigment");
    check(api->SetRenderState(d, D3DRS_CULLMODE, D3DCULL_NONE), "culling");
    check(api->SetRenderState(d, D3DRS_ZENABLE, TRUE), "depth test");
    check(api->SetRenderState(d, D3DRS_ZWRITEENABLE, TRUE), "depth write");
    check(api->SetRenderState(d, D3DRS_ALPHABLENDENABLE, FALSE), "opaque");
    const auto width = desc.Width, height = desc.Height;
    IDirect3DSurface9* read = nullptr;
    check(api->CreateOffscreenPlainSurface(d, width, height, desc.Format, D3DPOOL_SYSTEMMEM, &read, nullptr), "readback");
    Com<IDirect3DSurface9> readRef(read);
    Com<IDirect3DVertexShader9> unlitVS;
    Com<IDirect3DPixelShader9> unlitPS;
    if (basic && *basic) {
        // Stock Technique_Basic_Material_NoLighting_NoTexture passes VS c4.rgb through.
        require(!_wfopen_s(&file, basic, L"rb"), "open basic effect");
        DWORD basicVertex[205]{}, basicPixel[30]{};
        require(!fseek(file, 70856, SEEK_SET) && fread(basicVertex, sizeof basicVertex, 1, file) == 1 &&
                !fseek(file, 18700, SEEK_SET) && fread(basicPixel, sizeof basicPixel, 1, file) == 1, "read basic shaders");
        fclose(file);
        IDirect3DVertexShader9* uvs = nullptr;
        IDirect3DPixelShader9* ups = nullptr;
        check(api->CreateVertexShader(d, basicVertex, &uvs), "unlit VS");
        unlitVS.reset(uvs);
        check(api->CreatePixelShader(d, basicPixel, &ups), "unlit PS");
        unlitPS.reset(ups);
    }
    DWORD flatContact = 0;
    if (!debug) for (int scene : {0,1,2,3,4,5,6,7,8,9,10}) {
        if (bench && scene != 0) break;
        if (mask==2 && scene!=0 && scene!=6 && scene!=7 && scene!=8) continue;
        const bool ambientOnly = scene != 1;
        const bool open = scene >= 2 && scene <= 4;
        if (scene == 5) {
            // Identical positions and depths, varying authored normals across the face.
            for (auto& point : quad) point[3] = point[0] < 0 ? 0.f : .9f;
            upload(vb,quad);
        }
        // A flat ambient-red receiver and a nearer small blocker. The fixed
        // camera and transposed WVP match the stock brick shader contract.
        D3DMATRIX projection{};
        projection._11 = projection._22 = projection._34 = 1;
        projection._33 = 1.001f;
        projection._43 = -.101f;
        IDirect3DStateBlock9* held = nullptr;
        check(api->CreateStateBlock(d,D3DSBT_ALL,&held), "save AO test");
        Com<IDirect3DStateBlock9> restore(held);
        check(api->SetTransform(d,D3DTS_PROJECTION,&projection), "perspective");
        Com<IDirect3DCubeTexture9> probe;
        if (scene == 8 || bench == 3) {
            for (auto& point : quad) point[3] = .55f;
            upload(vb,quad);
            IDirect3DCubeTexture9* cube = nullptr;
            check(api->CreateCubeTexture(d,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&cube,nullptr),"probe");
            probe.reset(cube);
            for (int i=0;i<6;++i) {
                auto face = static_cast<D3DCUBEMAP_FACES>(i);
                D3DLOCKED_RECT texel{};
                check(cube->lpVtbl->LockRect(cube,face,0,&texel,nullptr,0),"probe lock");
                *static_cast<DWORD*>(texel.pBits) = 0xffffffff;
                check(cube->lpVtbl->UnlockRect(cube,face,0),"probe unlock");
            }
            check(api->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(cube)),"probe binding");
            const float eye[]{0,0,0,10};
            check(api->SetVertexShaderConstantF(d,10,eye,1),"probe camera");
        }
        check(api->SetPixelShaderConstantF(d,3,scene == 7 ? white : off,1), "emission");
        check(api->SetPixelShaderConstantF(d,5,white,1), "diffuse strength");
        check(api->SetPixelShaderConstantF(d,8,scene == 6 || scene == 7 ? red : off,1), "rim color");
        const float ambient[]{.6f,0,0,1};
        check(api->SetVertexShaderConstantF(d,17,ambientOnly && (scene < 6 || scene >= 9) ? ambient : off,1), "ambient");
        if (!ambientOnly) {
            const float light[]{0,0,1,0};
            check(api->SetVertexShaderConstantF(d,14,white,1), "upper hemisphere");
            check(api->SetVertexShaderConstantF(d,15,white,1), "lower hemisphere");
            check(api->SetVertexShaderConstantF(d,16,light,1), "direct light");
            check(api->SetVertexShaderConstantF(d,18,ambient,1), "direct red");
        }
        // Optional throughput check. Time a warmed batch with one GPU readback
        // at the end, and keep timing out of the shipped proxy.
        LARGE_INTEGER begin{}, end{}, freq{};
        for (int iteration=0; iteration < (bench ? 25 : 1); ++iteration) {
            if (bench && iteration == 5) {
                check(api->GetRenderTargetData(d,back,read), "flush warmup");
                QueryPerformanceFrequency(&freq);
                QueryPerformanceCounter(&begin);
            }
            check(api->Clear(d,0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0,1,0), "AO clear");
            check(api->BeginScene(d), "AO begin");
            if (bench == 3) check(api->SetPixelShaderConstantF(d,8,off,1),"reset pigment");
            for (bool nearObject : {false,true}) {
                if (open && nearObject) break;
                float scale = nearObject ? .55f : 3.f;
                float z = nearObject ? .76f : 1.f;
                // Tilt an unobstructed plane across both axes, including at a distance.
                const float slope = open ? 1.4f : (scene == 9 && !nearObject ? .15f : 0.f);
                if (scene == 3) { scale *= 18; z = 26.5f; }
                const float sx = scene == 4 ? 0.f : scale*slope, sy = scene == 4 ? scale*3.2f : sx*.4f;
                const float wvp[]{scale,0,0,0, 0,scale,0,0, sx*projection._33,sy*projection._33,projection._33,z*projection._33-.101f, sx,sy,1,z};
                check(api->SetVertexShaderConstantF(d,0,wvp,4), "AO WVP");
                check(api->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2), "AO draw");
            }
            if (scene == 10) {
                // An excluded draw in front must still block the AO composite.
                const float front[]{2,0,0,0, 0,2,0,0, 0,0,projection._33,.5f*projection._33-.101f, 0,0,1,.5f};
                check(api->SetVertexShaderConstantF(d,0,front,4),"foreground WVP");
                check(api->SetRenderState(d,D3DRS_ALPHATESTENABLE,TRUE),"exclude foreground");
                check(api->SetRenderState(d,D3DRS_ALPHAFUNC,D3DCMP_ALWAYS),"visible foreground");
                check(api->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2),"foreground draw");
                check(api->SetRenderState(d,D3DRS_ALPHATESTENABLE,FALSE),"restore alpha");
            }
            if (bench >= 2) {
                // Keep pixel coverage small, vary the number of captured draw calls.
                for (int i=0;i<1024;++i) {
                    const float x = float(i%32-16)*.05f, y = float(i/32-16)*.05f;
                    const float wvp[]{.08f,0,0,x, 0,.08f,0,y, 0,0,projection._33,.5f*projection._33-.101f, 0,0,1,.5f};
                    if (bench == 3) {
                        const float tint[]{float(i%17)/16.f,.5f,.25f,1};
                        check(api->SetPixelShaderConstantF(d,8,tint,1), "batch pigment");
                    }
                    check(api->SetVertexShaderConstantF(d,0,wvp,4), "batch WVP");
                    check(api->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2), "batch draw");
                }
            }
            check(api->Clear(d,0,nullptr,D3DCLEAR_ZBUFFER,0,1,0), "AO depth handoff");
            check(api->EndScene(d), "AO end");
            if (bench && iteration < 24) check(api->Present(d,nullptr,nullptr,nullptr,nullptr), "bench present");
        }
        check(api->GetRenderTargetData(d,back,read), "AO read");
        if (bench) {
            QueryPerformanceCounter(&end);
            std::printf("4K batch ms/frame %.3f\n", 1000.0*(end.QuadPart-begin.QuadPart)/freq.QuadPart/20);
            // Compare the final RGB frame across builds, outside the timed region.
            D3DLOCKED_RECT frame{};
            check(read->lpVtbl->LockRect(read,&frame,nullptr,D3DLOCK_READONLY),"benchmark lock");
            unsigned hash = 2166136261u;
            for (UINT y=0;y<height;++y) {
                auto* line = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(frame.pBits)+frame.Pitch*y);
                for (UINT x=0;x<width;++x) hash = (hash ^ (line[x] & 0xffffffu))*16777619u;
            }
            check(read->lpVtbl->UnlockRect(read),"benchmark unlock");
            std::printf("RGB %08x\n",hash);
            return;
        }
        D3DLOCKED_RECT lock{};
        check(read->lpVtbl->LockRect(read,&lock,nullptr,D3DLOCK_READONLY), "AO pixels");
        auto* row = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(lock.pBits)+lock.Pitch*(height/2));
        DWORD darkest = 255;
        for (UINT x=width*56/100+1; x<width*59/100; ++x) {
            DWORD r = (row[x] >> 16) & 255;
            if (r < darkest) darkest = r;
        }
        DWORD flat = (row[width/2] >> 16) & 255;
        if (open) {
            unsigned changed = 0;
            darkest = 255;
            // The far end of the steep plane projects to a narrow trapezoid.
            const UINT margin = scene == 4 ? 16 : 8;
            for (UINT y=height/2-height/margin; y<height/2+height/margin; ++y) {
                auto* line = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(lock.pBits)+lock.Pitch*y);
                for (UINT x=width/2-width/margin; x<width/2+width/margin; ++x) {
                    DWORD r = (line[x] >> 16) & 255;
                    if (r < darkest) darkest = r;
                    if (r != (mask ? 255u : 153u)) ++changed;
                }
            }
            std::printf("open scene=%d changed=%u min=%lu\n",scene,changed,darkest);
            require(!changed, "false occlusion on open slope");
        }
        if (mask==2) {
            require(scene==6 ? (flat>=20 && flat<=22) : flat==0, "Fresnel isolation mismatch");
            require((row[0]&0xffffff)==0 && (row[width/2]&0xffff)==0,"Fresnel color contamination");
        } else if (mask) {
            require(flat == 255 && (row[0] & 0xffffff) == 0xffffff, "isolated open visibility");
            if (!open) require(darkest < 250, "isolated contact missing");
            for (UINT x=0;x<width;++x) {
                const DWORD rgb = row[x] & 0xffffff;
                require(rgb == (rgb & 255)*0x010101, "scene color leaked into AO");
            }
        }
        check(read->lpVtbl->UnlockRect(read), "AO unlock");
        std::printf("AO enabled=%d scene=%d flat=%lu contact=%lu\n",ao,scene,flat,darkest);
        if (!mask && scene == 6)
            require(flat >= 20 && flat <= 22 && (ao ? darkest + 4 <= flat && darkest > 0 : darkest == flat), "full rim occlusion");
        if (!mask && scene == 7)
            require(flat == 255 && darkest == flat, "emission changed");
        if (!mask && scene == 8)
            require(flat >= 12 && flat <= 14 && (ao ? darkest < flat : darkest == flat), "reflection occlusion");
        if (scene == 8) {
            for (auto& point : quad) point[3] = 0;
            upload(vb,quad);
        }
        if (!mask && scene < 6 && !open) require(flat >= 151 && flat <= 155 && (ao ? darkest + 3 < flat : darkest == flat), "AO contact mismatch");
        if (!mask && scene==9)
            require(flat==153 && (ao ? darkest+3 < flat : darkest==flat), "sloped contact lost");
        if (!mask && scene==10) require(flat==153 && darkest==flat,"occlusion leaked onto foreground");
        if (scene == 0) flatContact = darkest;
        if (scene == 5) {
            std::printf("flat normals=%lu smooth normals=%lu\n",flatContact,darkest);
            require(ao ? darkest < flatContact : darkest == flatContact, "authored normal response");
            for (auto& point : quad) point[3] = 0;
            upload(vb,quad);
        }
        check(api->Present(d,nullptr,nullptr,nullptr,nullptr), "AO present");
        check(held->lpVtbl->Apply(held), "restore AO test");
    }
    if (mask) { check(original->lpVtbl->Apply(original), "restore isolated fixture"); return; }
    DWORD fullHalo = 0, halfHalo = 0;
    for (int mode : {0, 1, 2, 4, 5, 6, 10, 11, 7, 8, 9, 3}) {
        const bool unlit = mode >= 7 && mode <= 9;
        if (unlit) {
            if (!unlitVS) continue;
            check(api->SetVertexShader(d, unlitVS.get()), "bind unlit VS");
            check(api->SetPixelShader(d, unlitPS.get()), "bind unlit PS");
            const float tint[]{mode == 7 ? .5f : mode == 8 ? 1.f : .875f, 0, 0, 1};
            check(api->SetVertexShaderConstantF(d, 4, tint, 1), "unlit red");
            check(api->SetVertexShaderConstantF(d, 5, white, 1), "unlit alpha");
        } else if (mode == 3) {
            check(api->SetVertexShader(d, vs), "restore VS");
            check(api->SetPixelShader(d, ps), "restore PS");
            check(api->SetVertexShaderConstantF(d, 4, identity, 4), "restore world");
        }
        // A super brick at 1/15 should match the full authored source, and
        // saturated unlit red should match the full-strength authored source.
        if (mode == 11) check(api->SetPixelShader(d, superPS), "bind super brick");
        const float intensity[]{mode == 10 ? .5f : mode == 11 ? 1.f/15 : mode ? 1.f : 0.f, 1, 1, 1};
        check(api->SetPixelShaderConstantF(d, 3, intensity, 1), "intensity");
        IDirect3DSurface9* stock = nullptr;
        check(api->GetDepthStencilSurface(d, &stock), "retain stock depth");
        Com<IDirect3DSurface9> stockRef(stock);
        check(api->Clear(d, 0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0), "clear");
        check(api->BeginScene(d), "begin brick");
        check(api->DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2), "draw brick");
        IDirect3DSurface9 *rt = nullptr, *depth = nullptr;
        check(api->GetRenderTarget(d, 0, &rt), "active target");
        check(api->GetDepthStencilSurface(d, &depth), "active depth");
        Com<IDirect3DSurface9> rtRef(rt), depthRef(depth);
        check(api->SetRenderTarget(d, 0, rt), "rebind same target");
        check(api->SetDepthStencilSurface(d, depth), "rebind same depth");
        if (mode == 2) {
            // A foreground depth value covers the emitter.
            float nearMatrix[16];
            std::memcpy(nearMatrix, identity, sizeof identity);
            nearMatrix[10] = .5f;
            check(api->SetVertexShaderConstantF(d, 0, nearMatrix, 4), "near projection");
            check(api->SetPixelShaderConstantF(d, 3, off, 1), "opaque foreground");
            check(api->DrawIndexedPrimitive(d, D3DPT_TRIANGLELIST, 0, 0, 4, 0, 2), "occluder");
            check(api->SetVertexShaderConstantF(d, 0, identity, 4), "restore projection");
        }
        if (mode == 4) {
            check(api->Clear(d, 0, nullptr, D3DCLEAR_ZBUFFER, 0, 1, 0), "depth clear before overlay");
        }
        if (mode == 5) {
            check(api->SetDepthStencilSurface(d, nullptr), "depth handoff");
        }
        if (mode == 6) {
            check(api->SetRenderTarget(d, 0, back), "scene handoff");
        }
        if (mode == 3) {
            // Cover the right halo with an opaque green overlay. The left must still glow.
            const float x = width * .625f, y = height * .5f;
            const struct { float x, y, z, w; DWORD color; } ui[]{
                {x, y-12, 0, 1, 0xff00ff00}, {x+24, y, 0, 1, 0xff00ff00}, {x, y+12, 0, 1, 0xff00ff00}};
            const RECT clip{LONG(x), LONG(y)-12, LONG(x)+24, LONG(y)+12};
            check(api->SetScissorRect(d, &clip), "overlay clip");
            check(api->SetRenderState(d, D3DRS_SCISSORTESTENABLE, TRUE), "enable clip");
            check(api->SetVertexShader(d, nullptr), "overlay VS");
            check(api->SetPixelShader(d, nullptr), "overlay PS");
            check(api->SetRenderState(d, D3DRS_LIGHTING, FALSE), "overlay lighting");
            check(api->SetRenderState(d, D3DRS_ZENABLE, FALSE), "overlay depth");
            check(api->SetFVF(d, D3DFVF_XYZRHW | D3DFVF_DIFFUSE), "overlay layout");
            check(api->DrawPrimitiveUP(d, D3DPT_TRIANGLELIST, 1, ui, sizeof ui[0]), "overlay");
        }
        check(api->EndScene(d), "end brick");
        check(api->SetDepthStencilSurface(d, stock), "restore stock depth");
        check(api->GetRenderTargetData(d, back, read), "read brick");
        D3DLOCKED_RECT lock{};
        check(read->lpVtbl->LockRect(read, &lock, nullptr, D3DLOCK_READONLY), "pixel lock");
        const auto* row = reinterpret_cast<const DWORD*>(static_cast<BYTE*>(lock.pBits) + lock.Pitch * (height / 2));
        DWORD halo = row[width * 3 / 8 - 3] & 0xffffff;
        DWORD center = row[width / 2] & 0xffffff;
        DWORD farPixel = row[0] & 0xffffff;
        if (enabled && !debug && mode == 1) {
            // Sample the dark background outside the glowing vertical edge.
            auto redAt = [&](UINT distance) { return (row[width * 3 / 8 - distance] >> 16) & 255; };
            require(redAt(1) > redAt(8) && redAt(8) > redAt(24) && redAt(24) > 0,
                    "expected a soft inner glow and faint outer halo");
            // Keep the 1.20x preset slope limit unless the measured falloff requires more.
            DWORD maxStep = 0;
            for (UINT x = 2; x <= 64; ++x) {
                require(redAt(x) <= redAt(x-1), "non-monotonic halo falloff");
                DWORD step = redAt(x-1) - redAt(x);
                if (step > maxStep) maxStep = step;
            }
            std::printf("maximum halo step %lu\n",maxStep);
            require(maxStep <= 4, "uneven halo falloff");
            require(redAt(3) > 67, "expected stronger bloom than the previous preset");
            std::printf("edge red at 1, 8, 24, 64 pixels: %lu %lu %lu %lu\n",
                        redAt(1), redAt(8), redAt(24), redAt(64));
        }
        if (mode == 3) require((row[width * 5 / 8 + 3] & 0xffffff) == 0x00ff00, "overlay changed");
        check(read->lpVtbl->UnlockRect(read), "pixel unlock");
        std::printf("brick mode=%d center=%06lx halo=%06lx far=%06lx\n", mode, center, halo, farPixel);
        require(!farPixel && (mode != 1 || center), "brick coverage");
        if (mode == 1) fullHalo = halo;
        if (mode == 10) halfHalo = halo;
        if (mode == 11) require(halo == fullHalo, "superemissive scale mismatch");
        if (unlit) {
            if (debug || !enabled || mode == 7) require(!halo, "unexpected unlit halo");
            else if (mode == 8) {
                require(halo > 0 && halo == fullHalo, "unlit full strength mismatch");
            }
            else require(halo > 0 && halo < halfHalo && !(halo & 0xffff), "unlit falloff or color mismatch");
            if (debug) {
                if (mode == 7) require(center == 0x0000ff, "dim unlit mask");
                if (mode == 8) require(center == 0xffff00, "saturated unlit mask");
                if (mode == 9) require((center >> 16) > 180 && (center >> 16) < 200 &&
                    ((center >> 8) & 255) == (center >> 16) && !(center & 255), "unlit soft knee");
            } else require(center && !(center & 0xffff), "unlit red changed");
        } else if (debug) {
            const bool gray = (center >> 16) == (center & 255) && ((center >> 8) & 255) == (center & 255);
            require((mode == 0 || mode == 2) ? gray : center == 0x00ff00, "emission mask mismatch");
            require(!halo, "blur leaked into mask");
        } else {
            require((enabled && (mode == 1 || mode >= 3)) ? (halo >= 0x10000 && !(halo & 0xffff)) : !halo, "halo mismatch");
        }
        check(api->Present(d, nullptr, nullptr, nullptr, nullptr), "present brick");
    }
    check(original->lpVtbl->Apply(original), "restore fixture state");
}

void frame(IDirect3DDevice9* device, unsigned samples, unsigned generation, unsigned index) {
    auto* api = device->lpVtbl;
    IDirect3DSurface9 *back = nullptr, *depth = nullptr;
    check(api->GetRenderTarget(device, 0, &back), "backbuffer");
    check(api->GetDepthStencilSurface(device, &depth), "depth");
    const Com<IDirect3DSurface9> back_ref(back), depth_ref(depth);
    D3DSURFACE_DESC desc{};
    check(back->lpVtbl->GetDesc(back, &desc), "backbuffer description");

    IDirect3DTexture9* ui_texture = nullptr;
    check(api->CreateTexture(device, 64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
        D3DPOOL_DEFAULT, &ui_texture, nullptr), "UI texture");
    const Com<IDirect3DTexture9> ui_ref(ui_texture);
    IDirect3DSurface9* ui = nullptr;
    check(ui_texture->lpVtbl->GetSurfaceLevel(ui_texture, 0, &ui), "UI surface");
    const Com<IDirect3DSurface9> ui_surface(ui);
    check(api->SetDepthStencilSurface(device, nullptr), "detach depth");
    check(api->SetRenderTarget(device, 0, ui), "offscreen UI");
    check(api->Clear(device, 0, nullptr, D3DCLEAR_TARGET, 0xff008800, 1, 0), "UI clear");
    check(api->SetRenderTarget(device, 0, back), "scene target");
    check(api->SetDepthStencilSurface(device, depth), "scene depth");
    const D3DVIEWPORT9 viewport{0, 0, desc.Width, desc.Height, 0, 1};
    check(api->SetViewport(device, &viewport), "viewport");
    check(api->Clear(device, 0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
        0xff000000, 1, 0), "scene clear");
    {
        IDirect3DSurface9 *color = nullptr, *z = nullptr;
        check(api->GetRenderTarget(device, 0, &color), "active color");
        check(api->GetDepthStencilSurface(device, &z), "active depth");
        const Com<IDirect3DSurface9> color_ref(color), z_ref(z);
        D3DSURFACE_DESC c{}, d{};
        check(color->lpVtbl->GetDesc(color, &c), "MSAA color description");
        check(z->lpVtbl->GetDesc(z, &d), "MSAA depth description");
        require(static_cast<unsigned>(c.MultiSampleType) == samples && static_cast<unsigned>(d.MultiSampleType) == samples &&
            c.MultiSampleQuality == d.MultiSampleQuality, "unmatched MSAA surfaces");
        // A no-op rebind must not end the scene's private depth lifetime.
        check(api->SetRenderTarget(device, 0, color), "same-target rebind");
        check(api->SetDepthStencilSurface(device, z), "same-depth rebind");
    }
    check(api->BeginScene(device), "BeginScene");
    check(api->SetVertexShader(device, nullptr), "fixed vertex shader");
    check(api->SetPixelShader(device, nullptr), "fixed pixel shader");
    check(api->SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE), "FVF");
    const struct { D3DRENDERSTATETYPE state; DWORD value; } settings[] = {
        {D3DRS_ZENABLE, D3DZB_TRUE}, {D3DRS_ZWRITEENABLE, TRUE}, {D3DRS_LIGHTING, FALSE},
        {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_ALPHABLENDENABLE, FALSE},
        {D3DRS_MULTISAMPLEMASK, MAXDWORD}, {D3DRS_MULTISAMPLEANTIALIAS, FALSE}
    };
    for (const auto& setting : settings) check(api->SetRenderState(device, setting.state, setting.value), "render state");
    check(api->SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1), "color operation");
    check(api->SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE), "diffuse color");
    IDirect3DStateBlock9* state = nullptr;
    check(api->CreateStateBlock(device, D3DSBT_ALL, &state), "state block");
    const Com<IDirect3DStateBlock9> state_ref(state);
    check(api->SetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, TRUE), "temporary AA state");
    check(state->lpVtbl->Apply(state), "disable AA through state block");
    const struct Vertex { float x, y, z, rhw; DWORD color; } white[] = {
        {34.375f, 23.25f, .25f, 1, 0xffffffff}, {desc.Width-31.25f, desc.Height-29.125f, .25f, 1, 0xffffffff},
        {34.375f, desc.Height-29.125f, .25f, 1, 0xffffffff}
    };
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "white triangle");
    Vertex red[3];
    for (unsigned i = 0; i < 3; ++i) { red[i] = white[i]; red[i].z = .75f; red[i].color = 0xffff0000; }
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, red, sizeof(Vertex)), "occluded triangle");
    {
        IDirect3DVertexBuffer9* vertices = nullptr;
        IDirect3DIndexBuffer9* indices = nullptr;
        check(api->CreateVertexBuffer(device, sizeof(red), 0, 0, D3DPOOL_DEFAULT, &vertices, nullptr), "vertices");
        check(api->CreateIndexBuffer(device, 3 * sizeof(WORD), 0, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &indices, nullptr), "indices");
        const Com<IDirect3DVertexBuffer9> vertex_ref(vertices);
        const Com<IDirect3DIndexBuffer9> index_ref(indices);
        void* bytes = nullptr;
        check(vertices->lpVtbl->Lock(vertices, 0, 0, &bytes, 0), "vertex lock");
        std::memcpy(bytes, red, sizeof(red));
        check(vertices->lpVtbl->Unlock(vertices), "vertex unlock");
        const WORD order[] = {0, 1, 2};
        check(indices->lpVtbl->Lock(indices, 0, 0, &bytes, 0), "index lock");
        std::memcpy(bytes, order, sizeof(order));
        check(indices->lpVtbl->Unlock(indices), "index unlock");
        check(api->SetStreamSource(device, 0, vertices, 0, sizeof(Vertex)), "vertex binding");
        check(api->SetIndices(device, indices), "index binding");
        check(api->DrawPrimitive(device, D3DPT_TRIANGLELIST, 0, 1), "vertex-buffer draw");
        check(api->DrawIndexedPrimitive(device, D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1), "indexed draw");
        check(api->DrawIndexedPrimitiveUP(device, D3DPT_TRIANGLELIST, 0, 3, 1, order, D3DFMT_INDEX16,
            red, sizeof(Vertex)), "indexed UP draw");
        check(api->SetStreamSource(device, 0, nullptr, 0, 0), "vertex detach");
        check(api->SetIndices(device, nullptr), "index detach");
    }
    DWORD client_aa = TRUE;
    check(api->GetRenderState(device, D3DRS_MULTISAMPLEANTIALIAS, &client_aa), "client AA state");
    require(client_aa == FALSE, "the client's AA state was not restored");
    check(api->EndScene(device), "EndScene");

    IDirect3DSurface9* readback = nullptr;
    check(api->CreateOffscreenPlainSurface(device, desc.Width, desc.Height, desc.Format,
        D3DPOOL_SYSTEMMEM, &readback, nullptr), "readback surface");
    const Com<IDirect3DSurface9> readback_ref(readback);
    check(api->GetRenderTargetData(device, back, readback), "readback");
    D3DLOCKED_RECT lock{};
    check(readback->lpVtbl->LockRect(readback, &lock, nullptr, D3DLOCK_READONLY), "readback lock");
    unsigned fractional = 0, red_pixels = 0, white_pixels = 0;
    for (UINT y = 0; y < desc.Height; ++y) {
        const auto* row = reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits) + y * lock.Pitch);
        for (UINT x = 0; x < desc.Width; ++x) {
            const auto pixel = row[x] & 0x00ffffff;
            const auto r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
            if (r == g && g == b && r > 0 && r < 255) ++fractional;
            if (r > g) ++red_pixels;
            if (pixel == 0x00ffffff) ++white_pixels;
        }
    }
    check(readback->lpVtbl->UnlockRect(readback), "readback unlock");
    require(red_pixels == 0 && white_pixels > 1000, "depth/color corruption");
    require(samples ? fractional > 100 : fractional == 0, "fractional coverage mismatch");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "Present");
    std::printf("frame,%u,%u,%u,%u,%u,%u,%u\n", generation, index, samples, desc.Width, desc.Height, fractional, white_pixels);
}

void negative_controls(IDirect3DDevice9* device) {
    auto* api = device->lpVtbl;
    IDirect3DSurface9 *back = nullptr, *depth = nullptr;
    check(api->GetRenderTarget(device, 0, &back), "negative backbuffer");
    check(api->GetDepthStencilSurface(device, &depth), "negative depth");
    const Com<IDirect3DSurface9> back_ref(back), depth_ref(depth);
    const D3DRECT partial{0, 0, 100, 100};
    const auto flags = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    check(api->Clear(device, 1, &partial, flags, 0, 1, 0), "partial clear");
    IDirect3DSurface9* unchanged = nullptr;
    check(api->GetRenderTarget(device, 0, &unchanged), "partial-clear target");
    require(unchanged == back, "partial clear incorrectly enabled MSAA");
    unchanged->lpVtbl->Release(unchanged);
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "partial-clear Present");

    check(api->Clear(device, 0, nullptr, flags, 0, 1, 0), "interrupted scene clear");
    // Rebinding the original single-sample depth interrupts AA; subsequent geometry uses the original target.
    check(api->SetDepthStencilSurface(device, depth), "interrupted depth handoff");
    check(api->BeginScene(device), "negative BeginScene");
    const struct Vertex { float x, y, z, rhw; DWORD color; } white[] = {
        {10, 10, .25f, 1, 0xffffffff}, {100, 100, .25f, 1, 0xffffffff}, {10, 100, .25f, 1, 0xffffffff}
    };
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "late geometry");
    check(api->EndScene(device), "negative EndScene");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "interrupted Present");

    check(api->Clear(device, 0, nullptr, flags, 0, 1, 0), "sample-mask scene clear");
    check(api->BeginScene(device), "sample-mask BeginScene");
    check(api->SetRenderState(device, D3DRS_MULTISAMPLEMASK, 1), "sample-mask control");
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "masked geometry");
    DWORD mask = 0;
    check(api->GetRenderState(device, D3DRS_MULTISAMPLEMASK, &mask), "sample-mask query");
    require(mask == 1, "intentional sample mask was overwritten");
    check(api->EndScene(device), "sample-mask EndScene");
    check(api->Present(device, nullptr, nullptr, nullptr, nullptr), "sample-mask Present");
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    require(argc == 3 || argc >= 6, "usage: fixture adapter.dll samples");
    const auto module = LoadLibraryW(argv[1]);
    require(module != nullptr, "adapter load failed");
    const auto create = reinterpret_cast<IDirect3D9* (WINAPI*)(UINT)>(GetProcAddress(module, "Direct3DCreate9"));
    require(create != nullptr, "Direct3DCreate9 export missing");
    const Com<IDirect3D9> factory(create(D3D_SDK_VERSION));
    require(bool(factory), "Direct3DCreate9 failed");
    const auto window = CreateWindowExW(0, L"STATIC", L"LU MSAA fixture", WS_OVERLAPPEDWINDOW,
        0, 0, 960, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "hidden fixture window failed");
    D3DPRESENT_PARAMETERS p{};
    p.BackBufferWidth = 640; p.BackBufferHeight = 360; p.BackBufferFormat = D3DFMT_X8R8G8B8;
    const int bench = argc == 10 ? (!wcscmp(argv[9], L"--plastic") ? 3 : !wcscmp(argv[9], L"--dense") ? 2 : !wcscmp(argv[9], L"--bench")) : 0;
    if (bench) { p.BackBufferWidth = 3840; p.BackBufferHeight = 2160; }
    p.BackBufferCount = 1; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.hDeviceWindow = window;
    p.Windowed = TRUE; p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_D24S8;
    p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    check(factory->lpVtbl->CreateDevice(factory.get(), D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &device), "CreateDevice");
    const Com<IDirect3DDevice9> device_ref(device);
    const auto samples = static_cast<unsigned>(_wtoi(argv[2]));
    const bool debug = argc >= 6 && _wtoi(argv[5]) != 0;
    for (unsigned generation = 0; generation < 3; ++generation) {
        if (generation) {
            if (generation == 1) {
                IDirect3DSurface9* held = nullptr;
                check(device->lpVtbl->GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &held), "held backbuffer");
                const auto blocked = device->lpVtbl->Reset(device, &p);
                held->lpVtbl->Release(held);
                require(blocked == D3DERR_INVALIDCALL, "expected failed Reset with outstanding client reference");
            }
            p.BackBufferWidth = generation == 1 ? 896 : 640;
            p.BackBufferHeight = generation == 1 ? 512 : 360;
            check(device->lpVtbl->Reset(device, &p), "Reset");
        }
        if (argc >= 6) test_bloom(device, argv[3], _wtoi(argv[4]) != 0, debug, argc >= 7 ? argv[6] : nullptr, argc >= 8 && _wtoi(argv[7]) != 0, argc >= 9 ? _wtoi(argv[8]) : 0, bench);
        if (bench) return 0;
        if (debug) continue;
        for (unsigned i = 0; i < 5; ++i) frame(device, samples, generation, i);
    }
    if (samples && !debug) negative_controls(device);
    DestroyWindow(window);
    return 0;
}
