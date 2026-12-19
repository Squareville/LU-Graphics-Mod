#include "fixture.h"
#include "geometry.h"

namespace fixture {
void shadow_test(IDirect3DDevice9* d,const wchar_t* world,const wchar_t* item,const wchar_t* circle,int view,bool bench,int samples,bool dense) {
    auto* a=d->lpVtbl;
    auto load=[](const wchar_t* path,long offset,auto& bytes) {
        FILE* f=nullptr;
        require(!_wfopen_s(&f,path,L"rb"),"open shadow fixture asset");
        require(!fseek(f,offset,SEEK_SET) && fread(bytes,sizeof bytes,1,f)==1,"read shadow asset");
        fclose(f);
    };
    IDirect3DSurface9* back=nullptr;
    check(a->GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back),"shadow backbuffer");
    Com<IDirect3DSurface9> hold(back);
    D3DSURFACE_DESC desc{};
    check(back->lpVtbl->GetDesc(back,&desc),"shadow dimensions");
    IDirect3DSurface9* read=nullptr;
    check(a->CreateOffscreenPlainSurface(d,desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&read,nullptr),"shadow readback");
    Com<IDirect3DSurface9> buffer(read);
    const bool transparency=view==25;
    const bool intermediate=view==22;
    if (transparency) view=4;
#ifdef LU_TEST_SKY
    Com<IDirect3DPixelShader9> sky;
    if (transparency) {
        std::wstring path(world);
        path.resize(path.find_last_of(L"/\\\\")+1);
        path+=L"skydome.fxo";
        DWORD bytes[81];
        load(path.c_str(),6948,bytes);
        IDirect3DPixelShader9* shader=nullptr;
        check(a->CreatePixelShader(d,bytes,&shader),"skydome");
        sky.reset(shader);
    }
#endif
    Com<IDirect3DTexture9> image;
    Com<IDirect3DSurface9> surface;
    const DWORD fullClear=D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL;
    const D3DRECT fullRect{0,0,LONG(desc.Width),LONG(desc.Height)};
    auto verifyTarget=[&](IDirect3DSurface9* expected,int count) {
        IDirect3DSurface9* active=nullptr;
        check(a->GetRenderTarget(d,0,&active),"active target");
        Com<IDirect3DSurface9> ref(active);
        D3DSURFACE_DESC actual{};
        check(active->lpVtbl->GetDesc(active,&actual),"target samples");
        require(!expected || active==expected,"auxiliary or composite replaced");
        require(int(actual.MultiSampleType)==count,"incorrect world MSAA");
    };
    if (intermediate) {
        view=4;
        auto makeTarget=[&](UINT w,UINT h) {
            IDirect3DTexture9* tex=nullptr;
            check(a->CreateTexture(d,w,h,1,D3DUSAGE_RENDERTARGET,desc.Format,D3DPOOL_DEFAULT,&tex,nullptr),"world texture");
            image.reset(tex);
            IDirect3DSurface9* rt=nullptr;
            check(tex->lpVtbl->GetSurfaceLevel(tex,0,&rt),"world surface");
            surface.reset(rt);
        };
        makeTarget(desc.Width/2,desc.Height/2);
        check(a->SetRenderTarget(d,0,surface.get()),"small auxiliary");
        check(a->Clear(d,0,nullptr,fullClear,0,1,0),"auxiliary clear");
        verifyTarget(surface.get(),0);
        makeTarget(desc.Width,desc.Height);
    }
    auto end=[&](bool slopeTest=false) {
        if (intermediate) {
            check(a->SetRenderTarget(d,0,back),"switch to composite");
            check(a->Clear(d,1,&fullRect,fullClear,0,1,0),"composite clear");
            verifyTarget(back,0);
        }
        check(a->EndScene(d),"shadow end");
        check(a->GetRenderTargetData(d,intermediate ? surface.get() : back,read),"shadow copy");
        D3DLOCKED_RECT r{};
        check(read->lpVtbl->LockRect(read,&r,nullptr,D3DLOCK_READONLY),"shadow lock");
        auto* row=reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits)+r.Pitch*(desc.Height/2));
        DWORD rgb=row[desc.Width/2]&0xffffff;
        if (slopeTest) {
            unsigned misses=0;
            for (int y=-8;y<8;++y) {
                auto* line=reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(row)+y*r.Pitch);
                for (int x=-8;x<8;++x) {
                    DWORD value=line[desc.Width/2+x]&0xffffff;
                    misses+=value!=0x808080 && value!=0x7f7f7f;
                }
            }
            std::printf("shadow slope: %u / 256 incorrect pixels\n",misses);
            require(!misses,"partial shadow on fully covered slope");
        }
        if (view>10 && view<15) {
            unsigned dark=0;
            for (int y=-16;y<16;++y) {
                auto* line=reinterpret_cast<DWORD*>(reinterpret_cast<BYTE*>(row)+y*r.Pitch);
                for (int x=-16;x<16;++x) dark+=(line[desc.Width/2+x]&0xffffff)!=0xffffff;
            }
            std::printf("unobstructed plane: %u / 1024 false shadows\n",dark);
            require(!dark,"self-shadow on an unobstructed plane");
        }
        check(read->lpVtbl->UnlockRect(read),"shadow unlock");
        std::printf("shadow view %d center %06lx\n",view,rgb);
        check(a->Present(d,nullptr,nullptr,nullptr,nullptr),"shadow present");
        return rgb;
    };
    auto begin=[&] {
        if (intermediate) {
            check(a->SetRenderTarget(d,0,surface.get()),"world bind");
            check(a->Clear(d,1,&fullRect,fullClear,0xffffffff,1,0),"world clear");
            verifyTarget(nullptr,samples);
        } else check(a->Clear(d,0,nullptr,fullClear,0xffffffff,1,0),"shadow clear");
        check(a->BeginScene(d),"shadow begin");
        check(a->SetRenderState(d,D3DRS_CULLMODE,D3DCULL_NONE),"shadow cull");
        check(a->SetRenderState(d,D3DRS_ZENABLE,TRUE),"shadow depth");
    };
    if(view==16) {
        using lu::rigidRole;
        using lu::Rigid;
        require(rigidRole(false,2147,1525)==Rigid::vehicle && rigidRole(false,1743,1150)==Rigid::vehicle &&
                rigidRole(true,2776,5846)==Rigid::misc && rigidRole(false,2397,1426)==Rigid::misc &&
                rigidRole(false,70,40)==Rigid::other,"rocket LODs and ambiguous launchpad trim");
        require(rigidRole(false,1450,1325)==Rigid::smash && rigidRole(false,1075,948)==Rigid::smash &&
                rigidRole(false,4,2)==Rigid::other,"smashable LODs");
        require(rigidRole(false,1684,1192)==Rigid::gear && rigidRole(false,889,734)==Rigid::gear &&
                rigidRole(true,419,682)==Rigid::gear && rigidRole(true,727,1112)==Rigid::gear &&
                rigidRole(false,533,919)!=Rigid::gear,"equipment variants and topology");
        for (auto [v,t] : {std::pair{180,236}, {612,1076}, {277,454}, {753,1294}, {1078,1706},
                          {597,1000}, {569,986}, {481,510}, {889,734}, {665,1196}, {1675,1554},
                          {779,1216}, {2736,2982}}) {
            auto role=rigidRole(false,v,t,true);
            require(role==Rigid::body || role==Rigid::gear,"character creation hairstyle");
        }
        require(rigidRole(false,569,986)==Rigid::other && rigidRole(true,569,986,true)==Rigid::other &&
                rigidRole(false,16,8,true)==Rigid::other && rigidRole(false,81,80,true)==Rigid::other,
                "hair must not promote loose bricks or shared scenery");
        require(rigidRole(true,490,1212,true)==Rigid::body && rigidRole(true,3583,7912,true)==Rigid::body,
                "older hair strips");
        lu::BrickMotion motion;
        for (int step : {0,1,1,2}) {
            float fixed[12]{},moving[12]{1};
            moving[3]=float(step);
            motion.begin();
            motion.add(1,247,212,moving);
            motion.add(0,247,212,fixed);
            bool cast=false;
            motion.finish([&](size_t i){require(i==1,"static brick promoted"); cast=true;});
            require(cast==(step!=0),"brick movement or rest");
        }
    }
    if(view==2 || view==23 || view==24) {
        BYTE bytes[16384];
        load(circle,128,bytes);
        IDirect3DTexture9* tex=nullptr;
        check(a->CreateTexture(d,128,128,1,0,D3DFMT_DXT3,D3DPOOL_MANAGED,&tex,nullptr),"circle texture");
        Com<IDirect3DTexture9> ref(tex);
        for(bool match:{false,true,true,false}) {
            // Reuse the same texture, including a mutation after a verified hit.
            if (!match) bytes[0]^=1;
            D3DLOCKED_RECT r{};
            check(tex->lpVtbl->LockRect(tex,0,&r,nullptr,0),"circle lock");
            for(int i=0;i<32;++i) std::memcpy(static_cast<BYTE*>(r.pBits)+i*r.Pitch,bytes+512*i,512);
            check(tex->lpVtbl->UnlockRect(tex,0),"circle unlock");
            if (!match) bytes[0]^=1;
            begin();
            check(a->SetFVF(d,D3DFVF_XYZRHW|D3DFVF_TEX1),"circle layout");
            // The coverage fixture selects diffuse. This quad needs the DDS again.
            for (auto op:{D3DTSS_COLOROP,D3DTSS_ALPHAOP})
                check(a->SetTextureStageState(d,0,op,D3DTOP_SELECTARG1),"circle op");
            for (auto arg:{D3DTSS_COLORARG1,D3DTSS_ALPHAARG1})
                check(a->SetTextureStageState(d,0,arg,D3DTA_TEXTURE),"circle source");
            check(a->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(tex)),"circle bind");
            check(a->SetRenderState(d,D3DRS_ZWRITEENABLE,FALSE),"circle depth");
            check(a->SetRenderState(d,D3DRS_ALPHABLENDENABLE,TRUE),"circle blend");
            check(a->SetRenderState(d,D3DRS_SRCBLEND,D3DBLEND_SRCALPHA),"circle src");
            check(a->SetRenderState(d,D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA),"circle dest");
            float w=float(desc.Width),h=float(desc.Height);
            float quad[][6]{{0,0,.5,1,0,0},{w,0,.5,1,1,0},{0,h,.5,1,0,1},{w,h,.5,1,1,1}};
            check(a->DrawPrimitiveUP(d,D3DPT_TRIANGLESTRIP,2,quad,sizeof quad[0]),"circle draw");
            DWORD writes=0;
            check(a->GetRenderState(d,D3DRS_COLORWRITEENABLE,&writes),"circle restore");
            require(writes==15,"circle write mask leaked");
            auto rgb=end();
            require((rgb==0xffffff)==(match && view!=24),"circle comparison mismatch");
        }
        return;
    }
    DWORD lit=0;
    LARGE_INTEGER start{},stop{},freq{};
#ifdef LU_TEST_NOENV
    constexpr int receiverPasses=12;
#else
    constexpr int receiverPasses=11;
#endif
    auto mock=GetModuleHandleW(L"lugraphics.dll");
    auto transition=mock ? GetProcAddress(mock,"SetFrontend") : nullptr;
    using Switch=void (__cdecl*)(int);
    Switch setFrontend;
    memcpy(&setFrontend,&transition,sizeof setFrontend);
    const int standardPasses=intermediate ? 3 : setFrontend ? 4 : view>=17 ? 11 : view==16 ? receiverPasses : view==7 || view==10 ? 4 : view>=3 ? 2 : 1;
    const int passes=bench ? 35 : standardPasses+((view==8 || view==10) ? 13 : 0);
    DWORD normalReference=0;
    for(int pass=0;pass<passes;++pass) {
        if (setFrontend) setFrontend(pass<3);
        const int extra=bench ? -1 : pass-standardPasses;
        const bool steepCrease=extra==7 || extra==8;
        const bool splitFace=extra==9;
        const bool overlap=extra==10 || extra==11;
        const bool occupiedStencil=extra==12;
        const bool slopeTest=overlap || occupiedStencil || splitFace || extra==0 || extra==1 || extra==2 || steepCrease;
        const bool foreground=extra==1 || extra==8;
        const bool normalTest=extra>=3 && extra<=6;
        if (bench && pass==5) {
            check(a->GetRenderTargetData(d,back,read),"flush shadow warmup");
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&start);
        }
        for(int kind:{0,1,2}) {
            if (view>=3 && kind==2) continue;
            bool blocker=kind==1;
            // Preserve rigid clip constants for foreground and crease draws.
            // Pad the candidate to the known 8/8 gear signature with degenerate
            // triangles. View 9 deliberately stays unclassified.
            const bool gearShape=view==8 || view==10 || view==11 || view==12;
            bool skin=(blocker && (view<8 || view==16)) || (view>=13 && view<=15);
            DWORD rigid[331],skinned[632],gear[300],brick[311],gearPixel[284];
            load(world,116888,rigid); load(world,100744,skinned); load(world,129656,brick);
            load(item,12864,gear); load(item,22204,gearPixel);
            IDirect3DVertexShader9* vs=nullptr;
            IDirect3DPixelShader9* ps=nullptr;
            check(a->CreateVertexShader(d,skin?skinned:kind==2?gear:rigid,&vs),"caster VS");
            check(a->CreatePixelShader(d,kind==2?gearPixel:brick,&ps),"caster PS");
            Com<IDirect3DVertexShader9> v(vs);
            Com<IDirect3DPixelShader9> p(ps);
            auto upload=[](auto* b,const auto& bytes) {
                void* ptr=nullptr;
                check(b->lpVtbl->Lock(b,0,sizeof bytes,&ptr,0),"geometry lock");
                std::memcpy(ptr,bytes,sizeof bytes);
                check(b->lpVtbl->Unlock(b),"geometry unlock");
            };
            float points[8][12]{{-.5f,-.5f,1,1},{0,.5f,1,1},{.5f,-.5f,1,1}};
            const WORD indices[24]{0,1,2};
            IDirect3DVertexBuffer9* vb=nullptr;
            IDirect3DIndexBuffer9* ib=nullptr;
            check(a->CreateVertexBuffer(d,sizeof points,0,0,D3DPOOL_MANAGED,&vb,nullptr),"caster vb");
            check(a->CreateIndexBuffer(d,sizeof indices,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr),"caster ib");
            Com<IDirect3DVertexBuffer9> vertices(vb);
            Com<IDirect3DIndexBuffer9> order(ib);
            if (!skin && (!blocker || steepCrease || extra==2) && view>=3 && (view<=10 || view==16)) for (auto& point : points) {
                // Align the receiver with the light for full-strength checks.
                point[3]=.624695f;
                point[5]=-.780869f;
            }
            if (splitFace && blocker) for (auto& point : points) {
                point[3]=-.96f;
                point[5]=-.28f;
            }
            if (normalTest && !blocker) for (auto& point : points) {
                point[3]=extra==3 ? .624695f : -.5f;
                point[5]=extra==3 ? -.780869f : -.8660254f;
                if (extra==5) { point[3]=0; point[5]=-1; }
                if (extra==6) { point[3]=-.96f; point[5]=-.28f; }
            }
            if (view==15) for (auto& point : points) {
                point[7]=pass ? .6f : -.6f;
                point[9]=-.8f;
            }
            upload(vb,points); upload(ib,indices);
            if(view<3 || !blocker) begin();
            check(a->SetFVF(d,(skin?D3DFVF_XYZB4|D3DFVF_LASTBETA_UBYTE4:D3DFVF_XYZ)|D3DFVF_NORMAL|D3DFVF_TEX1),"caster layout");
            check(a->SetStreamSource(d,0,vb,0,sizeof points[0]),"caster stream");
            check(a->SetIndices(d,ib),"caster indices");
            check(a->SetVertexShader(d,vs),"bind caster VS");
            check(a->SetPixelShader(d,ps),"bind caster PS");
            D3DMATRIX projection{};
            projection._11=projection._22=projection._34=1;
            projection._33=1.001f; projection._43=-.101f;
            check(a->SetTransform(d,D3DTS_PROJECTION,&projection),"caster perspective");
            const float identity[]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            const float white[]{1,1,1,1},clip[]{1,0,0,0,0,1,0,0,0,0,1.001f,-.101f,0,0,1,0};
            check(a->SetVertexShaderConstantF(d,0,identity,4),"bone");
            check(a->SetVertexShaderConstantF(d,4,identity,4),"world");
            check(a->SetVertexShaderConstantF(d,skin?57:13,white,1),"scale");
            check(a->SetVertexShaderConstantF(d,skin?48:0,clip,4),"clip");
            if (view>=17) {
                if (pass<4) {
                    DWORD pieceVS[317],piecePS[362];
                    load(world,176216,pieceVS);
                    load(world,359208,piecePS);
                    check(a->CreateVertexShader(d,pieceVS,&vs),"piece vs");
                    check(a->CreatePixelShader(d,piecePS,&ps),"piece ps");
                    v.reset(vs); p.reset(ps);
                    check(a->SetVertexShader(d,vs),"piece vertex shader");
                    check(a->SetPixelShader(d,ps),"piece pixel shader");
                    float model[12];
                    std::memcpy(model,identity,sizeof model);
                    if (pass>=2) model[3]=.01f;
                    check(a->SetVertexShaderConstantF(d,4,model,3),"piece pose");
                    check(a->SetVertexShaderConstantF(d,11,white,1),"piece scale");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"piece");
                } else {
                    // Reproduce the captured draw ranges with a repeated face.
                    static float mesh[21699][12]{};
                    std::memcpy(mesh,points,sizeof points);
                    static WORD faces[17250*3];
                    for (int j=0;j<17250*3;++j) faces[j]=WORD(j%3);
                    check(a->CreateVertexBuffer(d,sizeof mesh,0,0,D3DPOOL_MANAGED,&vb,nullptr),"model vb");
                    check(a->CreateIndexBuffer(d,sizeof faces,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr),"model ib");
                    vertices.reset(vb); order.reset(ib);
                    upload(vb,mesh); upload(ib,faces);
                    check(a->SetStreamSource(d,0,vb,0,sizeof points[0]),"model stream");
                    check(a->SetIndices(d,ib),"model indices");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,1450,0,1325),"unrelated brick");
                    require(end()==0x0000ffu,"brick mistaken for intact model");
                    begin();
                    DWORD barrierVS[315],barrierPS[343],crateVS[311],cratePS[368],swordVS[326],swordPS[302];
                    load(world,203732,barrierVS);
                    load(world,188712,barrierPS);
                    load(world,198320,crateVS);
                    load(world,180800,cratePS);
                    load(world,113948,swordVS);
                    load(world,95372,swordPS);
                    DWORD rocketVS[312],rocketPS[275];
                    load(world,49800,rocketVS);
                    load(world,355556,rocketPS);
                    const bool sword=pass==7;
                    check(a->CreateVertexShader(d,pass>=8?rocketVS:sword?swordVS:pass==4?barrierVS:crateVS,&vs),"model vs");
                    check(a->CreatePixelShader(d,pass>=8?rocketPS:sword?swordPS:pass==4?barrierPS:cratePS,&ps),"model ps");
                    v.reset(vs); p.reset(ps);
                    check(a->SetVertexShader(d,vs),"bind model vs");
                    check(a->SetPixelShader(d,ps),"bind model ps");
                    check(a->SetFVF(d,D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX1),"model layout");
                    check(a->SetVertexShaderConstantF(d,11,white,1),"model scale");
                    IDirect3DTexture9* logo=nullptr;
                    if (pass==6)
                        check(a->CreateTexture(d,1,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&logo,nullptr),"logo");
                    Com<IDirect3DTexture9> holdLogo(logo);
                    check(a->SetTexture(d,1,reinterpret_cast<IDirect3DBaseTexture9*>(logo)),"color sampler");
                    if (pass==8) check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,2599,0,1939),"nose cone");
                    else if (pass==9) check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,21699,0,17250),"launchpad");
                    else if (pass==10) check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLESTRIP,0,0,5092,0,11832),"small launchpad");
                    else if (sword) check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLESTRIP,0,0,533,0,919),"sword");
                    else if (pass==4) check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,1450,0,1325),"model");
                    else {
                        check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,1416,0,964),"near crate");
                        require(end()==(logo && view!=19 ? 0x00ff00u : 0x0000ffu),"near crate classification");
                        begin();
                        // Same buffers and logo, different lighting program at distance.
                        DWORD farVS[308],farPS[299];
                        load(world,168344,farVS);
                        load(world,348104,farPS);
                        check(a->CreateVertexShader(d,farVS,&vs),"far crate vs");
                        check(a->CreatePixelShader(d,farPS,&ps),"far crate ps");
                        v.reset(vs); p.reset(ps);
                        check(a->SetVertexShader(d,vs),"bind far crate vs");
                        check(a->SetPixelShader(d,ps),"bind far crate ps");
                        check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,1416,0,964),"far crate");
                    }
                }
                const int category=pass==7 ? 18 : pass==8 ? 20 : pass>=9 ? 21 : 19;
                const DWORD expected=view==category ? 0x0000ffu : pass==7 || pass==8 ? 0xffff00u : pass<2 || pass==5 ? 0x0000ffu : 0x00ff00u;
                require(end()==expected,"rigid caster classification");
                break;
            }
            if(view==15) {
                check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"normal preview");
                DWORD sample=end();
                std::printf("normal sample %06lx\n",sample);
                require((sample&255)>200 && ((sample>>8)&255)>110 && ((sample>>8)&255)<145 &&
                    (pass ? (sample>>16)>180 : (sample>>16)<75),"skinned normal preview");
                break;
            }
            if(view>10 && view<15) {
                // A single unobstructed triangle in both camera and light space.
                // First use grazing light, then tilt the plane toward the camera.
                float slope=pass ? 1.8f : 0.f;
                float light[]{pass ? 0.f : .99f,0,pass ? -1.f : -.14f,0};
                float plane[]{32,0,0,0, 0,32,0,0, 32*slope*projection._33,0,projection._33,
                    23*projection._33+projection._43, 32*slope,0,1,23};
                check(a->SetVertexShaderConstantF(d,skin?48:0,plane,4),"plane clip");
                check(a->SetVertexShaderConstantF(d,skin?60:16,light,1),"plane sun");
                check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,gearShape?8:3,0,gearShape?8:1),"open plane");
                end();
                break;
            }
            if(view>=3) {
                // The caster misses the center in camera space. Flip the light
                // to project its shadow onto the center of the receiver.
                float light[]{pass ? .624695f : -.624695f,0,-.780869f,0};
                // Nimbus Rock loses all directional inputs after the fog settles.
                if (intermediate && pass==2) light[0]=light[2]=0;
                float transform[]{1,0,0,blocker?.8f:0,0,1,0,0,0,0,1.001f,blocker?-.101f:.9f,0,0,1,blocker?0.f:1.f};
                if (blocker && (view==7 || view==10)) {
                    transform[0]=transform[5]=.58f;
                    if (!bench && pass==2) {
                        // Slide the same blocker toward the receiver along the light ray.
                        transform[3]=.24f;
                        transform[11]=.7f*1.001f-.101f;
                        transform[15]=.7f;
                    }
                }
                if (normalTest) {
                    // Fixed geometry and light. Only the authored receiver normal changes.
                    transform[0]=transform[5]=1;
                    transform[3]=blocker ? (extra>=5 ? .8f : 1.05f) : 0.f;
                } else if (slopeTest) {
                    // Tilt the receiver along both screen axes beneath a broad blocker.
                    transform[0]=transform[5]=4;
                    transform[3]=blocker ? 1.6f : 0;
                    transform[12]=blocker ? 0 : 1.4f;
                    transform[13]=blocker ? 0 : .6f;
                    transform[15]=blocker ? 0.f : 2.f;
                    transform[8]=projection._33*transform[12];
                    transform[9]=projection._33*transform[13];
                    transform[11]=projection._33*transform[15]+projection._43;
                } else if (!bench && (pass==3 || (setFrontend && pass==2)) && view!=16) {
                    // At z=94 the receiver is 46 light-space units from the
                    // old map center (outside its 40-unit half-width).
                    float shift=blocker ? 89.f : 93.f;
                    transform[0]=transform[5]=blocker ? 5.f : 24.f;
                    transform[3]=blocker ? 3.2f : 0.f;
                    transform[11]=shift*projection._33+projection._43;
                    transform[15]=shift;
                }
                // Cover the viewport in the throughput run so all pixels filter the map.
                if (bench && !blocker) transform[0]=transform[5]=16;
                check(a->SetVertexShaderConstantF(d,skin?48:0,transform,4),"shadow transform");
                check(a->SetVertexShaderConstantF(d,skin?60:16,light,1),"shadow light");
                check(a->SetVertexShaderConstantF(d,19,white,1),"shadow vertex pigment");
                check(a->SetPixelShaderConstantF(d,4,white,1),"shadow fade");
                check(a->SetPixelShaderConstantF(d,8,white,1),"shadow pigment");
                check(a->SetVertexShaderConstantF(d,17,white,1),"shadow ambient");
                check(a->SetPixelShaderConstantF(d,5,white,1),"shadow scale");
            }
            const bool basicFloor=view==16 && !bench && pass>=3 && pass<=8;
            const bool textured=basicFloor && pass>=6;
            const int shadeCase=textured ? pass-3 : pass;
            if (basicFloor && !blocker) {
                std::wstring path(world);
                path.resize(path.find_last_of(L"/\\")+1);
                path+=L"basicshaders.fxo";
                DWORD floorVS[120],floorPS[55],texturePS[57];
                load(path.c_str(),67852,floorVS);
                load(path.c_str(),60196,floorPS);
                load(path.c_str(),17032,texturePS);
                check(a->CreateVertexShader(d,floorVS,&vs),"floor vs");
                check(a->CreatePixelShader(d,textured?texturePS:floorPS,&ps),"floor ps");
                v.reset(vs); p.reset(ps);
                check(a->SetVertexShader(d,vs),"bind floor vs");
                check(a->SetPixelShader(d,ps),"bind floor ps");
                check(a->SetFVF(d,D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX1),"floor layout");
                const DWORD tint=shadeCase==3 ? 0xff808080u : shadeCase==4 ? 0xffdf8080u : 0xffff8080u;
                Com<IDirect3DTexture9> floorTexture;
                if (textured) {
                    IDirect3DTexture9* tex=nullptr;
                    check(a->CreateTexture(d,1,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&tex,nullptr),"floor texture");
                    floorTexture.reset(tex);
                    D3DLOCKED_RECT lock{};
                    check(tex->lpVtbl->LockRect(tex,0,&lock,nullptr,0),"floor lock");
                    // Zero alpha must not punch a hole. Red comes from texture, blue from tint.
                    *static_cast<DWORD*>(lock.pBits)=(tint&0xff0000u)|0xffffu;
                    check(tex->lpVtbl->UnlockRect(tex,0),"floor unlock");
                    check(a->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(tex)),"floor bind");
                }
                const DWORD pigment=textured ? 0xffff8080u : tint;
                for (auto& point:points) std::memcpy(point+6,&pigment,sizeof pigment);
                upload(vb,points);
                check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"unlit floor");
                if (textured) check(a->SetTexture(d,0,nullptr),"floor restore");
            } else if (view==16 && !bench && !blocker && pass>=10) {
                // Nexus Tower uses vertex-lit surfaces with and without reflections.
                const bool reflective=pass==10;
                DWORD towerVS[299],towerPS[275],plainVS[334],plainPS[107];
                if (reflective) {
                    load(world,402184,towerVS);
                    load(world,355556,towerPS);
                } else {
                    std::wstring path(world);
                    path.resize(path.find_last_of(L"/\\")+1);
                    path+=L"legopplighting_noenv.fxo";
                    load(path.c_str(),271764,plainVS);
                    load(path.c_str(),257836,plainPS);
                }
                check(a->CreateVertexShader(d,reflective?towerVS:plainVS,&vs),"tower vs");
                check(a->CreatePixelShader(d,reflective?towerPS:plainPS,&ps),"tower ps");
                v.reset(vs); p.reset(ps);
                check(a->SetVertexShader(d,vs),"bind tower vs");
                check(a->SetPixelShader(d,ps),"bind tower ps");
                check(a->SetFVF(d,D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX1),"tower layout");
                check(a->SetVertexShaderConstantF(d,reflective?11:10,white,1),"tower scale");
                for (auto& point:points) std::memset(point+6,0xff,sizeof(DWORD));
                upload(vb,points);
                check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"tower receiver");
            } else if (view==16 && !blocker) {
                if (pass==2 && !bench) {
                    // An alpha hole in front of a shadowed opaque receiver must
                    // leave that surface in both the depth and the coverage replay.
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"behind grass");
                    check(a->SetVertexShaderConstantF(d,0,clip,4),"foreground grass");
                }
                std::wstring path(world);
                path.resize(path.find_last_of(L"/\\")+1);
                path+=L"flair.fxo";
                DWORD flairVS[314],otherVS[289],flairPS[57];
                load(path.c_str(),7492,otherVS);
                load(path.c_str(),8924,flairVS); load(path.c_str(),8672,flairPS);
                check(a->CreateVertexShader(d,pass==9 && !bench ? otherVS : flairVS,&vs),"flair vs");
                check(a->CreatePixelShader(d,flairPS,&ps),"flair ps");
                v.reset(vs); p.reset(ps);
                check(a->SetVertexShader(d,vs),"bind flair vs");
                check(a->SetPixelShader(d,ps),"bind flair ps");
                D3DVERTEXELEMENT9 layout[]{
                    {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
                    {0,12,D3DDECLTYPE_D3DCOLOR,0,D3DDECLUSAGE_COLOR,1},
                    {0,16,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
                IDirect3DVertexDeclaration9* decl=nullptr;
                check(a->CreateVertexDeclaration(d,layout,&decl),"flair layout");
                Com<IDirect3DVertexDeclaration9> holdDecl(decl);
                check(a->SetVertexDeclaration(d,decl),"flair decl");
                for (auto& point:points) {
                    DWORD tint=0xffffffff;
                    std::memcpy(point+3,&tint,4);
                }
                // Do not overwrite the captured receiver stream.
                check(a->CreateVertexBuffer(d,sizeof points,0,0,D3DPOOL_MANAGED,&vb,nullptr),"grass vb");
                vertices.reset(vb);
                upload(vb,points);
                check(a->SetStreamSource(d,0,vb,0,sizeof points[0]),"grass stream");
                check(a->SetVertexShaderConstantF(d,11,white,1),"flair color");
                if(pass==9 && !bench) check(a->SetVertexShaderConstantF(d,10,white,1),"alternate flair color");
                IDirect3DTexture9* texture=nullptr;
                check(a->CreateTexture(d,1,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr),"flair texture");
                Com<IDirect3DTexture9> holdTexture(texture);
                D3DLOCKED_RECT locked{};
                check(texture->lpVtbl->LockRect(texture,0,&locked,nullptr,0),"flair lock");
                *static_cast<DWORD*>(locked.pBits)=pass && (pass!=2 || bench) ? 0x7fffffff : 0x7e000000;
                check(texture->lpVtbl->UnlockRect(texture,0),"flair unlock");
                check(a->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(texture)),"flair sampler");
                check(a->SetRenderState(d,D3DRS_ALPHATESTENABLE,TRUE),"flair alpha");
                check(a->SetRenderState(d,D3DRS_ALPHAFUNC,D3DCMP_GREATEREQUAL),"flair compare");
                check(a->SetRenderState(d,D3DRS_ALPHAREF,127),"flair reference");
                check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"grass");
                check(a->SetRenderState(d,D3DRS_ALPHATESTENABLE,FALSE),"restore test");
                check(a->SetTexture(d,0,nullptr),"restore sampler");
            } else check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,gearShape?8:3,0,gearShape?8:1),"candidate draw");
#ifdef LU_TEST_SKY
            if (transparency && !blocker) blendLayer(d,desc.Width,desc.Height,0,false,sky.get());
#endif
            if (overlap && !blocker) {
                for(int i=0;i<extra-9;++i)
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"coincident receiver");
            }
            if (occupiedStencil && !blocker)
                check(a->Clear(d,0,nullptr,D3DCLEAR_STENCIL,0,1,1),"game stencil clear");
            if (dense && bench && !blocker) {
                for (int i=0;i<1024;++i) {
                    float tile[]{.05f,0,0,(i%32-15.5f)/20, 0,.05f,0,(i/32-15.5f)/20,
                                 0,0,projection._33,.5f*projection._33+projection._43, 0,0,1,.5f};
                    check(a->SetVertexShaderConstantF(d,0,tile,4),"tile transform");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"tile draw");
                }
            }
            if(view>=3) {
                if(!blocker) continue;
                if (bench && pass>=2) {
                    check(a->EndScene(d),"shadow benchmark end");
                    check(a->Present(d,nullptr,nullptr,nullptr,nullptr),"shadow benchmark present");
                    continue;
                }
                if (foreground) {
                    // A closer surface excluded from the replay must still pass untouched.
                    float front[]{1,0,0,0,0,1,0,0,0,0,projection._33,projection._43,0,0,1,0};
                    if (steepCrease) {
                        // At 2.95 the foreground is beyond the one-texel allowance
                        // from z=3, but closer to the receiver than its neighbor.
                        front[15]=1.95f;
                        front[11]=projection._33*front[15]+projection._43;
                    }
                    check(a->SetVertexShaderConstantF(d,0,front,4),"excluded foreground");
                    check(a->SetRenderState(d,D3DRS_ALPHATESTENABLE,TRUE),"exclude from replay");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"foreground");
                    check(a->SetRenderState(d,D3DRS_ALPHATESTENABLE,FALSE),"restore opaque");
                }
                if (extra==2 || splitFace) {
                    // A second shadowed face barely misses the pixel center but
                    // covers some of the same pixel's native MSAA samples.
                    float edge[]{1,0,0,.25f+.2f/desc.Width,0,1,0,0,0,0,projection._33,
                                 1.99f*projection._33+projection._43,0,0,1,1.99f};
                    check(a->SetVertexShaderConstantF(d,0,edge,4),"crease clip");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"crease");
                }
                if (steepCrease) {
                    // Two planes intersect just beyond the pixel center. At +1 pixel
                    // the second is >1 shadow texel closer, at MSAA samples <1.
                    float slope=-.06f*desc.Width/6.f;
                    float edge[]{.1f,0,0,0, 0,.1f,0,0,
                                 .1f*slope*projection._33,0,0,3.006f*projection._33+projection._43,
                                 .1f*slope,0,0,3.006f};
                    check(a->SetVertexShaderConstantF(d,0,edge,4),"steep crease clip");
                    check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,3,0,1),"steep crease");
                }
                if (transparency) blendLayer(d,desc.Width,desc.Height,0x80ff0000);
                DWORD pixel=end(extra==0);
                if (transparency) {
                    // Half red over a white or half-shadowed receiver.
                    int background=pass ? 64 : 127;
                    require(std::abs(int(pixel>>16)-background-128)<=2 &&
                            std::abs(int(pixel>>8&255)-background)<=2 &&
                            std::abs(int(pixel&255)-background)<=2,"shadow composited over particle");
                    continue;
                }
                if (basicFloor) {
                    // Only red varies. Its brightness must protect all channels.
                    const int target=shadeCase==3 ? 64 : shadeCase==4 ? 96 : 128;
                    std::printf("unlit floor %d %06lx\n",pass,pixel);
                    require(std::abs(int(pixel&255)-target)<=1,"unlit floor shadow weight");
                    continue;
                }
                if (steepCrease && !foreground) {
                    std::printf("steep crease %06lx\n",pixel);
                    require(pixel==0x808080 || pixel==0x7f7f7f,"bright steep MSAA crease");
                }
                if (normalTest) {
                    if (extra==6) require(pixel==0xffffff,"away-facing receiver darkened");
                    else if (extra==5) require((pixel&255)>=153 && (pixel&255)<=158,"cosine-weighted shadow");
                    else if (extra==3) normalReference=pixel;
                    else require(pixel!=normalReference,"authored normal did not affect shadow lookup");
                    continue;
                }
                // With the side facing away from the light, only samples on the side should be brighter.
                if (splitFace && samples) require(pixel>0x808080 && pixel<0xffffff,"mixed face shadow weights");
                if (extra==2 || (splitFace && !samples)) require(pixel==0x808080 || pixel==0x7f7f7f,"bright MSAA crease");
                if (overlap || occupiedStencil)
                    require(pixel==0x808080 || pixel==0x7f7f7f,"shadow applied repeatedly or skipped");
                if (slopeTest) {
                    if (foreground) require(pixel==lit,"shadow leaked onto foreground");
                    continue;
                }
                if(!pass) lit=pixel;
                else if(view==3) require(lit==0xffffff && pixel==0,"isolated directional shadow");
                else if(view==6 || view==9) require(lit && lit==pixel,"unexpected scenery shadow");
                else if(setFrontend && pass==2) require(pixel==lit,"front end should omit distant shadow");
                else if(pass==3 && view!=16) require(pixel==0x808080 || pixel==0x7f7f7f,"distant shadow outside old map");
                else if(intermediate && pass==2) require(pixel==lit,"stale sun shadow after transition");
                else if(pass==2) require(pixel==0x808080 || pixel==0x7f7f7f,"PCSS contact should harden");
                else if(view==7 || view==10) require(lit==0xffffff && pixel>0x808080 && pixel<lit,"PCSS penumbra");
                else if(view==4 || view==8 || view==16) require(lit==0xffffff && (pixel==0x808080 || pixel==0x7f7f7f),"50% shadow");
                else require(lit>pixel && pixel>0,"directional shadow composite");
                continue;
            }
            require(end()==(skin?0x00ff00u:kind==2?0xffff00u:0x0000ffu),"caster class mismatch");
        }
    }
    if (bench) {
        check(a->GetRenderTargetData(d,back,read),"flush shadow benchmark");
        QueryPerformanceCounter(&stop);
        std::printf("4K shadow mode %d %.3f ms/frame\n",view,1000.*(stop.QuadPart-start.QuadPart)/(30.*freq.QuadPart));
    }
}
} // namespace fixture
