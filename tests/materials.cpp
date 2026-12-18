#include "fixture.h"

namespace fixture {
// Exercise the production hash policy with the original rigid brick shader pair.
// CMake verifies the FXO digest. No game shader bytes are shipped with the mod.
void materialTest(IDirect3DDevice9* d, const wchar_t* path, bool enabled, bool debug, const wchar_t* basic, bool ao, int mask, int bench, bool gameplay) {
    // The tuned fixture uses a subpixel AO radius and a wider, dimmer halo.
    const bool tuned=mask==-1;
    if (tuned) { mask=0; ao=false; }
    auto* api = d->lpVtbl;
    FILE* file = nullptr;
    require(!_wfopen_s(&file, path, L"rb"), "open world effect");
    DWORD vertex[331]{}, pixel[311]{};
    require(!fseek(file, 116888, SEEK_SET) && fread(vertex, sizeof vertex, 1, file) == 1 &&
            !fseek(file, 129656, SEEK_SET) && fread(pixel, sizeof pixel, 1, file) == 1, "read brick shaders");
    Com<IDirect3DVertexShader9> mappedVS;
    Com<IDirect3DPixelShader9> mappedPS;
    if (mask>=5) {
        // Stock brick darkSampler variant from the same pinned world effect.
        DWORD mv[317]{},mp[388]{};
        require(!fseek(file,176216,SEEK_SET) && fread(mv,sizeof mv,1,file)==1 &&
                !fseek(file,158916,SEEK_SET) && fread(mp,sizeof mp,1,file)==1,"read mapped shaders");
        IDirect3DVertexShader9* v=nullptr;
        IDirect3DPixelShader9* p=nullptr;
        check(api->CreateVertexShader(d,mv,&v),"mapped VS");
        check(api->CreatePixelShader(d,mp,&p),"mapped PS");
        mappedVS.reset(v);
        mappedPS.reset(p);
    }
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
    float quad[][11]{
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
    DWORD flatContact = 0, grazingRed = 0;
    if (!debug) for (int scene : {0,1,2,3,4,5,6,7,8,9,10}) {
        if (bench && scene != 0) break;
        if (mask>=3) check(api->SetVertexShaderConstantF(d,19,white,1),"neutral pigment");
        const bool points=mask>=17;
        if (points) {
            if (scene) break;
            for (auto& point:quad) point[5]=-1;
            upload(vb,quad);
        }
        const bool ssr=mask>=8 && !points;
        const bool highlight=mask>=5 && !ssr && !points;
        const bool fogMask=mask==10 && (scene==6 || scene==8 || scene==9);
        const bool dual=mask==10 && scene==3;
        const bool minifigMap=mask==10 && scene<2;
        const bool mapped=minifigMap || dual || ((highlight || mask==10) && scene==2);
        const bool plastic=mask==8 || mask==14;
        const bool darkReflection=(plastic || mask==9) && scene==9;
        const bool grazing=darkReflection || ((plastic || mask==9) && scene==2);
        const bool contact=plastic && scene==3;
        const bool pavement=(plastic || mask==13) && scene==4;
        if (ssr) {
            const bool materialScene=mask==11 ? scene<=2 : mask==10 ? mapped || fogMask : scene==0;
            if (!pavement && !contact && !grazing && !materialScene) continue;
            if (dual) {
                // Stock two-UV plastic. Reverse UV0 to catch accidental reuse for gloss.
                DWORD mv[296]{},mp[469]{};
                require(!_wfopen_s(&file,path,L"rb"),"open dual UV effect");
                require(!fseek(file,75864,SEEK_SET) && fread(mv,sizeof mv,1,file)==1 &&
                        !fseek(file,66276,SEEK_SET) && fread(mp,sizeof mp,1,file)==1,"dual UV data");
                fclose(file);
                IDirect3DVertexShader9* v=nullptr;
                IDirect3DPixelShader9* p=nullptr;
                check(api->CreateVertexShader(d,mv,&v),"dual UV VS");
                mappedVS.reset(v);
                check(api->CreatePixelShader(d,mp,&p),"dual UV PS");
                mappedPS.reset(p);
                check(api->SetFVF(d,D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX2),"dual UV layout");
                for (auto& point:quad) {
                    point[9]=point[6];
                    point[7]=1-point[6];
                    point[6]=0;
                }
            }
            // A tilt sends the eye ray from the right-hand dark receiver
            // back across the small red quad in front of it.
            for (auto& point:quad) {
                // For grazing incidence the near quad reflects the red background.
                // One uninterrupted slope with matching normals must never reflect itself.
                point[3]=pavement ? .624695f : grazing ? -.984808f : -.40f;
                point[5]=pavement ? -.780869f : grazing ? -.173648f : -.916515f;
            }
            upload(vb,quad);
        } else if (highlight) {
            if (!mapped && scene!=0 && scene!=6 && scene!=7 && scene!=9) continue;
            // At screen center V=(0,0,-1). N bisects V and the mirrored sun.
            for (auto& point:quad) {
                point[3]=scene==9 ? -.48f : -.424264f;
                point[4]=scene==9 ? .64f : .565685f;
                point[5]=scene==9 ? -.6f : -.707107f;
            }
            upload(vb,quad);
        } else if (mask>=3 && scene!=0 && scene!=2 && scene!=10) continue;
        if (mask==2 && scene!=0 && scene!=6 && scene!=7 && scene!=8) continue;
        const bool ambientOnly = scene != 1;
        const bool open = !ssr && !mapped && scene >= 2 && scene <= 4;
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
        if (fogMask) {
            // Starbase 3001 sets both linear fog distances to 1000. Also
            // exercise a cutoff in front of the receiver and a reversed range.
            float end=scene==6 ? 1000.f : .25f;
            float start=scene==9 ? 1000.f : end;
            check(api->SetRenderState(d,D3DRS_FOGENABLE,TRUE),"enable fog");
            check(api->SetRenderState(d,D3DRS_FOGTABLEMODE,D3DFOG_LINEAR),"linear fog");
            check(api->SetRenderState(d,D3DRS_FOGSTART,std::bit_cast<DWORD>(start)),"fog start");
            check(api->SetRenderState(d,D3DRS_FOGEND,std::bit_cast<DWORD>(end)),"fog end");
        }
        if (mask==11 && scene) {
            // Pinned polished and noise-mapped metallic shader pairs.
            std::wstring metal(path);
            metal.resize(metal.find_last_of(L"/\\")+1);
            metal+=L"metallic.fxo";
            DWORD mv[292]{},mp[293]{};
            FILE* asset=nullptr;
            require(!_wfopen_s(&asset,metal.c_str(),L"rb"),"metal file");
            bool brushed=scene==2;
            require(!fseek(asset,brushed ? 17924 : 25260,SEEK_SET) &&
                fread(mv,sizeof(DWORD),brushed ? 280 : 292,asset)==(brushed ? 280u : 292u) &&
                !fseek(asset,brushed ? 32420 : 56064,SEEK_SET) &&
                fread(mp,sizeof(DWORD),brushed ? 293 : 234,asset)==(brushed ? 293u : 234u),"metal data");
            fclose(asset);
            IDirect3DVertexShader9* v=nullptr;
            IDirect3DPixelShader9* p=nullptr;
            check(api->CreateVertexShader(d,mv,&v),"metal VS");
            mappedVS.reset(v);
            check(api->CreatePixelShader(d,mp,&p),"metal PS");
            mappedPS.reset(p);
            check(api->SetVertexShader(d,v),"bind metal VS");
            check(api->SetPixelShader(d,p),"bind metal PS");
        }
        Com<IDirect3DTexture9> gloss;
        if (mapped) {
            IDirect3DTexture9* texture=nullptr;
            check(api->CreateTexture(d,minifigMap ? 512 : 2,minifigMap ? 512 : 1,1,0,
                    minifigMap ? D3DFMT_DXT5 : D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr),"specular map");
            gloss.reset(texture);
            D3DLOCKED_RECT texels{};
            check(texture->lpVtbl->LockRect(texture,0,&texels,nullptr,0),"gloss lock");
            if (minifigMap) {
                std::wstring map(path);
                map.resize(map.find_last_of(L"/\\")+1);
                map+=L"../../mesh/minifig/minifig_ks.dds";
                FILE* asset=nullptr;
                require(!_wfopen_s(&asset,map.c_str(),L"rb") && !fseek(asset,128,SEEK_SET),"stock minifig gloss");
                auto blocks=static_cast<BYTE*>(texels.pBits);
                for (int row=0;row<128;++row)
                    require(fread(blocks+row*texels.Pitch,2048,1,asset)==1,"minifig gloss blocks");
                fclose(asset);
                if (scene==1) blocks[8]^=1; // Same alpha and dimensions, different RGB.
            } else {
                auto pixels=static_cast<DWORD*>(texels.pBits);
                pixels[0]=0x00ff0000; // red, zero cubemap weight
                pixels[1]=0xff000080; // half blue, full cubemap weight
            }
            check(texture->lpVtbl->UnlockRect(texture,0),"gloss unlock");
            check(api->SetVertexShader(d,mappedVS.get()),"mapped vertex shader");
            check(api->SetPixelShader(d,mappedPS.get()),"mapped pixel shader");
            check(api->SetTexture(d,1,reinterpret_cast<IDirect3DBaseTexture9*>(texture)),"bind gloss");
            check(api->SetSamplerState(d,1,D3DSAMP_MAGFILTER,D3DTEXF_POINT),"point gloss");
        }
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
        if (points) {
            check(api->SetPixelShaderConstantF(d,8,white,1),"light pigment");
            check(api->SetPixelShaderConstantF(d,7,white,1),"light gloss");
        }
        const float ambient[]{.6f,0,0,1}, neutral[]{.6f,.6f,.6f,1};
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
                if ((open || mapped || pavement) && nearObject) break;
                if (highlight || mapped) {
                    float sun[]{.6f,.8f,0,0}, sky[]{0,0,1,0}, overhead[]{0,1,0,0};
                    check(api->SetVertexShaderConstantF(d,14,scene==9 ? overhead : sky,1),"sky tint");
                    check(api->SetVertexShaderConstantF(d,16,scene==6 ? overhead : sun,1),"sun direction");
                    check(api->SetVertexShaderConstantF(d,17,red,1),"ambient tint");
                    check(api->SetVertexShaderConstantF(d,19,off,1),"black plastic");
                    check(api->SetPixelShaderConstantF(d,7,white,1),"specular");
                    check(api->SetPixelShaderConstantF(d,8,off,1),"black rim");
                    if (mapped) {
                        check(api->SetVertexShaderConstantF(d,11,white,1),"mapped scale");
                        check(api->SetVertexShaderConstantF(d,12,sky,1),"mapped sky");
                        check(api->SetVertexShaderConstantF(d,14,sun,1),"mapped sun");
                        check(api->SetVertexShaderConstantF(d,15,red,1),"mapped ambient");
                        check(api->SetVertexShaderConstantF(d,17,off,1),"mapped black");
                        check(api->SetPixelShaderConstantF(d,3,white,1),"mapped strength");
                        check(api->SetPixelShaderConstantF(d,4,sun,1),"mapped direct");
                        check(api->SetPixelShaderConstantF(d,5,white,1),"mapped specular");
                        check(api->SetPixelShaderConstantF(d,6,off,1),"mapped rim");
                    }
                } else if (mask==15 || mask==16) {
                    const float blueRail[]{0,0,.6f,1}, orangeBackdrop[]{.6f,.3f,0,1};
                    check(api->SetVertexShaderConstantF(d,17,nearObject ? blueRail : orangeBackdrop,1),"rail colors");
                } else if (mask>=3) check(api->SetVertexShaderConstantF(d,17,(pavement || nearObject!=(grazing && !darkReflection)) ? ambient : ssr ? off : neutral,1),"bounce donor");
                float scale = nearObject ? .55f : 3.f;
                float z = nearObject ? .76f : 1.f;
                // Leave visible background behind the reflected ray at a shallow angle.
                if (grazing && !nearObject) { scale=6.f; z=2.f; }
                // Tilt an unobstructed plane across both axes, including at a distance.
                const float slope = open ? 1.4f : (scene == 9 && !ssr && !nearObject ? .15f : 0.f);
                if (contact) z=nearObject ? .94f : 1.f;
                else if (scene == 3) { scale *= 18; z = 26.5f; }
                const float sx = pavement ? scale*.8f : scene == 4 ? 0.f : scale*slope;
                const float sy = pavement ? 0.f : scene == 4 ? scale*3.2f : sx*.4f;
                // Pixel-aligned rails. Test a narrower target at the default traversal budget.
                const bool rail=(mask==15 || mask==16) && nearObject;
                const float span=rail ? (mask==16 ? 32.f : 64.f)*(z+.5f)/width : scale;
                const float shift=rail ? (span-z-.5f)/width : 0;
                const float wvp[]{span,0,0,shift, 0,scale,0,0, sx*projection._33,sy*projection._33,projection._33,z*projection._33-.101f, sx,sy,1,z};
                if (mask==23 || mask==24) {
                    check(api->SetVertexShader(d,unlitVS.get()),"point unlit vertex");
                    check(api->SetPixelShader(d,unlitPS.get()),"point unlit pixel");
                    check(api->SetVertexShaderConstantF(d,4,white,1),"point unlit tint");
                    check(api->SetVertexShaderConstantF(d,5,white,1),"point unlit alpha");
                }
                check(api->SetVertexShaderConstantF(d,0,wvp,4), "AO WVP");
                check(api->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2), "AO draw");
            }
            if (mapped) {
                check(api->SetTexture(d,1,nullptr),"unbind gloss before replay");
                check(api->SetSamplerState(d,1,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR),"change sampler before replay");
            }
            if (scene == 10) {
                if (mask>=3) check(api->SetVertexShaderConstantF(d,17,neutral,1),"neutral foreground");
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
            if (!bench && !scene && ao && !mask)
                blendLayer(d,width,height,0xff000080,true);
            if (!scene && (mask==6 || mask==7))
                blendLayer(d,width,height,0x80000000);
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
            if (!scene && ao && !mask) require((row[x]&255)==128,"AO darkened additive particle");
        }
        DWORD flat = (row[width/2] >> 16) & 255;
        if (points) {
            DWORD rgb=row[width/2]&0xffffff;
            std::printf("point view %d rgb %06lx\n",mask-17,rgb);
            if (mask==36 || mask==38) require(std::abs(int(rgb&255)-26)<=2,"area diffuse");
            else if (mask==37 || mask==42) require(!rgb,"area back face or range");
            else if (mask==39) require((rgb&255)>100 && (rgb&255)<128,"area specular");
            else if (mask==40 || mask==44) require(rgb==0x404040,"area coverage");
            else if (mask==43) require((rgb&255)>140 && (rgb&255)<200,"area composite");
            else if (mask==45) require((rgb&255)>0 && (rgb&255)<25,"offset panel");
            else if (mask==34 || mask==35) {
                if (gameplay) require((rgb&255)>153,"gameplay light missing");
                else require(rgb==0xae1515,"equipment light leaked into character select");
            }
            else if (mask==28 || mask==32) require(std::abs(int(rgb&255)-220)<=3,"inner diffuse or specular cone");
            else if (mask==29) require(std::abs(int(rgb&255)-110)<=6,"penumbra midpoint");
            else if (mask==30 || mask==31) require(!rgb,"outside cone or facing away");
            else if (mask==33 || mask==41) {
                unsigned whitePixels=0;
                for (UINT y=0;y<height;++y) {
                    auto line=reinterpret_cast<const DWORD*>(static_cast<BYTE*>(lock.pBits)+lock.Pitch*y);
                    for (UINT x=0;x<width;++x) if ((line[x]&0xffffff)==0xffffff) ++whitePixels;
                }
                require(whitePixels>0,"missing light guides");
            }
            else if (mask==27) require(!rgb,"culled light still contributes coverage");
            else if (mask==26) require(std::abs(int(rgb&255)-110)<=2,"light fade midpoint");
            else if (mask==25) require((rgb&255)>153,"point lighting stack");
            else if (mask==17) require((rgb&255)>((rgb>>8)&255) && (rgb&255)>153,"blue light missing on red floor");
            else if (mask==18) require(rgb==0x3080ff,"influence guide");
            else if (mask==23) require((rgb&255)>0,"unlit receiver missing");
            else if (mask==24) require(!rgb,"unlit exclusion");
            else if (mask==22) require(rgb==0x404040,"one light coverage");
            else require((rgb&255)>0 && (rgb&255)>flat,"missing blue light");
            check(read->lpVtbl->UnlockRect(read),"light unlock");
            check(api->Present(d,nullptr,nullptr,nullptr,nullptr),"light present");
            check(restore->lpVtbl->Apply(restore.get()),"restore light");
            continue;
        }
        if (ssr) {
            auto redAt=[&](UINT percent){return (row[width*percent/100]>>16)&255;};
            std::printf("SSR %d left=%lu middle=%lu reflected=%lu edge=%lu tail=%lu far=%lu\n",
                mask,redAt(42),flat,redAt(58),redAt(60),redAt(61),redAt(70));
            if (fogMask) {
                require(redAt(58)==(scene==6 ? 255u : 0u),"SSR mask with equal or reversed fog distances");
            } else if (mask==16) {
                unsigned hits=0,misses=0;
                for (UINT x=width*52/100;x<width*70/100;++x) {
                    if ((row[x]&0xff00)==0xff00) ++hits;
                    if (row[x]&255) ++misses;
                }
                std::printf("Hi-Z thin rail hits=%u misses=%u\n",hits,misses);
                require(hits && misses,"traversal must resolve thin rail and empty space");
            } else if (mask==15) {
                // Inspect the reflected color before Fresnel weighting on the right-hand plane.
                DWORD peakBlue=0, peakRed=0;
                for (UINT x=width*52/100;x<width*70/100;++x) {
                    peakBlue=std::max(peakBlue,row[x]&255);
                    peakRed=std::max(peakRed,(row[x]>>16)&255);
                }
                std::printf("rail blue=%lu red=%lu\n",peakBlue,peakRed);
                require(peakBlue>=145 && peakRed<=4,"orange background leaked into blue rail");
            } else if (mask==13 && !pavement) {
                require(redAt(58)>0 && !redAt(70),"confidence must distinguish hits from misses");
            } else if (pavement) {
                DWORD peak=0;
                for (UINT x=width*3/8;x<width*5/8;++x)
                    peak=std::max(peak,(row[x]>>16)&255);
                DWORD expected=mask==13 ? 0 : 153;
                std::printf("pavement peak=%lu base=%lu\n",peak,expected);
                require(peak==expected && flat==expected,"pavement reflected itself");
            } else if (contact) {
                // Same plane and roughness as scene 0, with a much shorter ray.
                std::printf("contact %lu %lu %lu %lu\n",redAt(55),redAt(56),redAt(57),redAt(58));
                // Require a steep falloff across the edge at both fixture resolutions.
                require(redAt(55)>20 && redAt(56)>redAt(57)+20 && !redAt(58),"lost sharp contact reflection");
            } else if (darkReflection) {
                // Inverting donor and receiver must invert the blended result
                // around 153, including partially confident filtered edges.
                std::printf("grazing bright=%lu dark=%lu\n",grazingRed,redAt(47));
                require(redAt(47)<153 && std::abs(int(grazingRed+redAt(47))-153)<=3,
                        "dark reflection must replace the same share of the receiver");
            } else if (grazing) {
                grazingRed=redAt(47);
                std::printf("grazing %d response=%lu\n",mask,grazingRed);
                require(plastic ? redAt(47)>40 : redAt(47)<25,"grazing strength");
            } else if (mask==11) {
                int roughness=scene==0 ? 64 : scene==1 ? 26 : 140;
                require(std::abs(int(redAt(58))-roughness)<=1,"wrong reflection roughness");
            } else if (minifigMap) {
                for (int x : {42,58})
                    require(scene==0 ? redAt(x)==255 : redAt(x)>=88 && redAt(x)<=98,"stock minifig gloss classification");
            } else if (dual) require(redAt(42)==255 && redAt(58)==255,"overlay alpha must leave plastic fully reflective");
            else if (mapped) require(std::abs(int(redAt(42))-89)<=1 && redAt(58)==255,"reflection must follow map alpha");
            else {
                require((mask==12 || flat==153) && !redAt(42) && !redAt(70),"SSR changed donor or miss");
                require(redAt(58)>0,"missing reflected quad");
                if (mask==8) require(redAt(58)>=22,"plastic lost local contrast");
                if (plastic) require(redAt(60)>0 && redAt(60)<20,"plastic edge stayed sharp");
                if (mask==9) require(redAt(58)<25 && redAt(61)>0 && redAt(61)<redAt(60),
                                     "rough reflection must soften across the hit boundary");
            }
            check(read->lpVtbl->UnlockRect(read),"SSR unlock");
            check(api->Present(d,nullptr,nullptr,nullptr,nullptr),"SSR present");
            check(held->lpVtbl->Apply(held),"restore SSR test");
            continue;
        }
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
                    if (r != (mask==3 ? 0u : mask==4 || !mask ? 153u : 255u)) ++changed;
                }
            }
            std::printf("open scene=%d changed=%u min=%lu\n",scene,changed,darkest);
            require(!changed, "false occlusion on open slope");
        }
        if (highlight) {
            DWORD rgb=row[width/2]&0xffffff;
            std::printf("highlight scene=%d rgb=%06lx\n",scene,rgb);
            // 50% strength * 50% sky * cos(45 degrees) * 0.6 horizontal sun = 27/255.
            // Tilted normal gives 255 * .25 * .8 * .6 * pow(.98995,96) = 12.
            if (mapped) {
                const DWORD left=row[width/2-2]&0xffffff, right=row[width/2+2]&0xffffff;
                std::printf("mapped left=%06lx right=%06lx\n",left,right);
                require((left&0xffff)==0 && (left>>16)>=24 && (left>>16)<=30,"red specular mask");
                require(right>=11 && right<=16,"half blue specular mask");
            } else if (scene==0 || scene==9) {
                DWORD channel=scene==0 ? rgb&255 : (rgb>>8)&255;
                DWORD expected=scene==0 ? (mask==5 ? 27 : 13) : mask==7 ? 22 : 12;
                require(channel>=expected-2 && channel<=expected+2,"mirrored environment highlight");
                require((rgb & (scene==0 ? 0xff00 : 0xff))==0,"sky tint leak");
                if (mask==5) require(flat>=expected-2 && flat<=expected+2,"ambient tint missing");
            } else if (mask==5) require(!rgb,"overhead or emissive fill");
            require(!(row[0]&0xffffff),"highlight outside geometry");
        } else if (mask>=3) {
            int peak=0;
            for (UINT x=width*56/100+1; x<width*59/100; ++x) {
                int delta=int((row[x]>>16)&255)-int(row[x]&255);
                if (delta>peak) peak=delta;
            }
            std::printf("bounce scene=%d red excess=%d center=%lu\n",scene,peak,flat);
            require(scene==0 ? peak>0 : peak==0,"bounce contact mismatch");
            require(mask==3 ? flat==0 : flat>0,"bounce preview isolation");
        } else if (mask==2) {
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
            DWORD maxStep = 0;
            for (UINT x = 2; x <= 64; ++x) {
                require(redAt(x) <= redAt(x-1), "non-monotonic halo falloff");
                DWORD step = redAt(x-1) - redAt(x);
                if (step > maxStep) maxStep = step;
            }
            std::printf("maximum halo step %lu\n",maxStep);
            require(maxStep <= 4, "uneven halo falloff");
            if (tuned) {
                require(redAt(3)>=33 && redAt(3)<=40,"half bloom intensity");
                require(redAt(64)>0,"wider bloom radius");
            } else require(redAt(3) >= 60 && redAt(3) <= 64, "unexpected bloom intensity at the edge");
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
} // namespace fixture
