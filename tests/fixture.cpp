#include "msaa.h"
#include "trace_vertices.h"
#include "gtao.h"
#include <bit>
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

#include "BlurReflection.h"
#include "ComposeReflection.h"

void reconstructionTest(IDirect3DDevice9* d) {
    auto api=d->lpVtbl;
    Com<IDirect3DPixelShader9> shader;
    check(lu::create_pixel_shader(d,reinterpret_cast<const DWORD*>(ComposeReflection),shader),"compose shader");
    for (int size:{16,17}) {
        int half=(size+1)/2, first=size%2 ? 0 : 1, center=8+first;
        lu::TextureTarget mask,color,distance,result;
        for (auto* t:{&mask,&result})
            check(lu::create_texture_target(d,size,size,*t,D3DFMT_A8R8G8B8),"native target");
        for (auto* t:{&color,&distance})
            check(lu::create_texture_target(d,half,half,*t,D3DFMT_A8R8G8B8),"trace target");
        auto fill=[&](lu::TextureTarget& t,DWORD value,RECT* r=nullptr) {
            check(api->ColorFill(d,t.surface.get(),r,value),"reconstruction input");
        };
        // x + z = constant in view space. Adjacent pixels differ by more
        // than the raw depth tolerance, despite lying on the same plane.
        fill(mask,0x59bf80ff);
        IDirect3DTexture9* linear=nullptr;
        check(api->CreateTexture(d,size,size,1,0,D3DFMT_R32F,D3DPOOL_MANAGED,&linear,nullptr),"linear depth");
        Com<IDirect3DTexture9> depth(linear);
        D3DLOCKED_RECT plane{};
        check(linear->lpVtbl->LockRect(linear,0,&plane,nullptr,0),"plane lock");
        for (int y=0;y<size;++y) {
            auto row=reinterpret_cast<float*>(static_cast<BYTE*>(plane.pBits)+y*plane.Pitch);
            for (int x=0;x<size;++x) row[x]=.35f*size/(2*x+1);
            if (y==2) row[center+1]=.125f;
        }
        check(linear->lpVtbl->UnlockRect(linear,0),"plane unlock");
        RECT differentMaterial{center+1,3,center+2,4};
        fill(mask,0x19bf80ff,&differentMaterial);
        fill(color,0);
        RECT highlight{4,0,5,half};
        fill(color,0xffffffff,&highlight);
        fill(distance,0xffffffff);
        float params[]{1,1,0,0,1.f/size,1.f/size,1.f/half,1.f/half,0,0,4,0,2,2,float(first),float(first)};
        IDirect3DTexture9* inputs[]{color.texture.get(),distance.texture.get(),depth.get()};
        check(api->BeginScene(d),"compose begin");
        check(lu::draw_pixel_pass(d,result.surface.get(),size,size,shader.get(),depth.get(),
            D3DTEXF_POINT,params,mask.texture.get(),false,inputs,true),"compose pass");
        check(api->EndScene(d),"compose end");
        IDirect3DSurface9* surface=nullptr;
        check(api->CreateOffscreenPlainSurface(d,size,size,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&surface,nullptr),"compose surface");
        Com<IDirect3DSurface9> read(surface);
        check(api->GetRenderTargetData(d,result.surface.get(),surface),"compose copy");
        D3DLOCKED_RECT data{};
        check(surface->lpVtbl->LockRect(surface,&data,nullptr,D3DLOCK_READONLY),"compose lock");
        auto sample=[&](int x,int y) {
            auto row=static_cast<BYTE*>(data.pBits)+y*data.Pitch;
            return int(reinterpret_cast<DWORD*>(row)[center+x]&255);
        };
        std::printf("width %d confidence %d %d %d %d %d\n",size,sample(-2,8),sample(-1,8),sample(0,8),sample(1,8),sample(2,8));
        for (int i:{-1,1}) {
            require(std::abs(sample(i,8)-128)<=4,"slope lost midpoint");
            require(std::abs(sample(i*2,8)-32)<=4,"asymmetric reconstruction");
        }
        require(std::abs(sample(0,8)-191)<=4,"highlight peak");
        require(!sample(1,2) && !sample(1,3),"reflection crossed receiver boundary");
        check(surface->lpVtbl->UnlockRect(surface),"compose unlock");
        for (DWORD i=0;i<5;++i) check(api->SetTexture(d,i,nullptr),"unbind compose input");
    }
}

// Move a one-pixel highlight across the old two-to-three pixel stride threshold.
// Adjacent scanlines also exercise a half-pixel shift and a depth discontinuity.
void spatialTest(IDirect3DDevice9* d) {
    auto api=d->lpVtbl;
    constexpr int size=640, mid=size/2;
    Com<IDirect3DPixelShader9> shader;
    check(lu::create_pixel_shader(d,reinterpret_cast<const DWORD*>(BlurReflection),shader),"blur shader");
    lu::TextureTarget depth,mask,color,distance,result;
    for (auto* t:{&depth,&mask,&color,&distance,&result})
        check(lu::create_texture_target(d,size,size,*t,D3DFMT_A8R8G8B8),"blur target");
    IDirect3DSurface9* surface=nullptr;
    check(api->CreateOffscreenPlainSurface(d,size,size,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&surface,nullptr),"blur readback");
    Com<IDirect3DSurface9> read(surface);
    for (int axis:{0,1}) {
        for (DWORD i=0;i<4;++i) check(api->SetTexture(d,i,nullptr),"unbind test input");
        auto fill=[&](lu::TextureTarget& t,DWORD value,int x,int y,int w,int h) {
            RECT r=axis ? RECT{y,x,y+h,x+w} : RECT{x,y,x+w,y+h};
            check(api->ColorFill(d,t.surface.get(),&r,value),"blur input");
        };
        fill(mask,0xff8080ff,0,0,size,size);
        fill(depth,0xffffffff,0,0,size,size);
        fill(distance,0xff3f0000,0,0,size,size);
        fill(distance,0xff400000,0,mid+1,size,1);
        fill(color,0,0,0,size,size);
        fill(color,0xffffffff,mid,mid,1,4);
        fill(color,0x80808080,mid,mid+2,2,1);
        fill(depth,0xff800000,mid,mid+3,1,1);
        constexpr float pitch=1.f/size;
        float params[]{1,4,0,0,pitch,pitch,pitch,pitch,0,0,0,float(axis),1,1,0,0};
        IDirect3DTexture9* inputs[]{color.texture.get(),distance.texture.get()};
        check(api->BeginScene(d),"blur begin");
        check(lu::draw_pixel_pass(d,result.surface.get(),size,size,shader.get(),depth.texture.get(),
              D3DTEXF_POINT,params,mask.texture.get(),false,inputs,true),"blur pass");
        check(api->EndScene(d),"blur end");
        check(api->GetRenderTargetData(d,result.surface.get(),surface),"blur copy");
        D3DLOCKED_RECT data{};
        check(surface->lpVtbl->LockRect(surface,&data,nullptr,D3DLOCK_READONLY),"blur lock");
        auto sample=[&](int x,int y) {
            auto row=static_cast<BYTE*>(data.pBits)+(mid+(axis ? x : y))*data.Pitch;
            DWORD c=reinterpret_cast<DWORD*>(row)[mid+(axis ? y : x)];
            require((c>>24)==(c&255),"blur separated radiance from confidence");
            return int(c&255);
        };
        std::printf("axis %d center=%d adjacent=%d\n",axis,sample(0,0),sample(1,0));
        require(sample(0,0)>0 && sample(0,0)<128,"blur missing");
        for (int i=-8;i<=8;++i) {
            int a=sample(i,0);
            require(a>0 && a<=sample(i/2,0),"gaps in spatial filter");
            require(std::abs(a-sample(i,1))<=1,"blur jumps with ray length");
            require(std::abs(2*sample(i,2)-a-sample(i-1,0))<=2,"unstable subpixel motion");
            if (i) require(!sample(i,3),"blur crossed depth boundary");
        }
        check(surface->lpVtbl->UnlockRect(surface),"blur unlock");
    }
}

void traceTest(IDirect3DDevice9* d) {
    FILE* sink=nullptr;
    require(!tmpfile_s(&sink),"trace temp file");
    lu::VertexTrace trace(sink);
    auto a=d->lpVtbl;
    for (auto samples:{D3DMULTISAMPLE_NONE,D3DMULTISAMPLE_2_SAMPLES,D3DMULTISAMPLE_4_SAMPLES}) {
        IDirect3DSurface9* rt=nullptr;
        check(a->CreateRenderTarget(d,32,32,D3DFMT_X8R8G8B8,samples,0,FALSE,&rt,nullptr),"pick target");
        Com<IDirect3DSurface9> held(rt);
        check(a->BeginScene(d),"pick begin");
        for (unsigned id:{1u,256u,4096u}) {
            check(a->ColorFill(d,rt,nullptr,(lu::pickCheck(id)<<16)|id),"encode ID");
            require(lu::readId(d,rt,{14,13})==id,"inspector readback");
        }
        check(a->EndScene(d),"pick end");
    }
    float points[16][4]{};
    for (int i=0;i<16;++i) {points[i][0]=float(i)-3.125f;points[i][1]=i*26.f;points[i][2]=1.5f;}
    IDirect3DVertexBuffer9* vb=nullptr;
    check(a->CreateVertexBuffer(d,sizeof points,D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&vb,nullptr),"trace VB");
    Com<IDirect3DVertexBuffer9> hold(vb);
    {
        lu::ShadowSettings settings;
        require(settings.coverage(1)==40 && settings.coverage(0)==160,"default coverage");
        settings.frontendDistance=32;
        settings.distance=96;
        require(settings.coverage(1)==32 && settings.coverage(0)==96 && settings.coverage(-1)==96,
            "scene coverage fallback");
        lu::Catalog catalog;
        catalog.objects[1].group=catalog.objects[2].group=lu::Group::misc;
        catalog.objects[3].group=lu::Group::vehicles;
        lu::Gtao frame;
        frame.shadowSettings.catalog=&catalog;
        frame.states.resize(4);
        frame.draws.resize(4);
        for (int i=0;i<4;++i) {
            vb->lpVtbl->AddRef(vb);
            frame.states[i].vb.reset(vb);
            frame.states[i].stride=16;
            frame.draws[i].vertex_count=i<2 ? 16 : 16+i;
        }
        lu::matchOwners(frame,[](void* ctx,lot::Report emit,lot::Stats*) {
            auto v=static_cast<lu::Gtao*>(ctx)->states[0].vb.get();
            for (int id:{1,2,3}) {
                if (id<3) emit(ctx,{0,id,16,v,nullptr,16,0});
                emit(ctx,{0,id,18,v,nullptr,16,0});
                emit(ctx,{0,id,19,v,v,16,0});
            }
            return 0;
        });
        require(frame.states[0].group==lu::Group::misc && frame.states[1].owners.second==2,"shared owners");
        require(frame.states[2].owners.conflict && frame.states[2].group==lu::Group::other,"owner disagreement");
        require(!frame.states[3].owners.first,"wrong index buffer");

        wchar_t ini[MAX_PATH]{};
        GetFullPathNameW(L"mesh-test.ini",MAX_PATH,ini,nullptr);
        catalog.load(ini);
        require(catalog.meshes.size()==2 && catalog.meshes.at(6743).size()==1 &&
            catalog.meshes.at(6678).size()==1,"mesh syntax");
        for (int id:{6743,6678}) catalog.objects[id].group=lu::Group::other;
        frame.states.clear();
        frame.states.resize(8);
        frame.draws.resize(8);
        for (unsigned i=0;i<8;++i) frame.draws[i].vertex_count=100+i;
        lu::matchOwners(frame,nullptr,[](void* ctx,lot::PathReport emit,lot::Stats*) {
            lot::Node rack{nullptr,"S01__VendorRack",true},other{nullptr,"S01__Dock",false};
            unsigned n=100;
            for (auto name:{"S01__Lod_0","S01__Lod_1","S01__Lod_2"}) {
                lot::Node lod{&rack,name,false},leaf{&lod,nullptr,false};
                emit(ctx,{0,6743,n++},&leaf);
            }
            emit(ctx,{0,6743,103},&other);
            emit(ctx,{0,6678,104},&rack);
            lot::Node platform{nullptr,"S30__TreePlatform",false},sibling{nullptr,"S30__TreePlatform1",false};
            emit(ctx,{0,6678,105},&platform);
            emit(ctx,{0,6678,106},&sibling);
            emit(ctx,{0,6743,107},&rack);
            emit(ctx,{0,6743,107},&other);
            return 0;
        });
        lu::Categories disabled;
        disabled.misc=false;
        for (int i:{0,1,2,5}) require(frame.states[i].group==lu::Group::misc &&
            !disabled.allows(frame.states[i].group),"named mesh category");
        for (int i:{3,4,6}) require(frame.states[i].group==lu::Group::other,"mesh scope");
        require(frame.states[7].owners.conflict && frame.states[7].group==lu::Group::exclude,"shared mesh");
    }
    void* ptr=nullptr;
    check(vb->lpVtbl->Lock(vb,0,0,&ptr,0),"upload trace");
    memcpy(ptr,points,sizeof points);
    check(vb->lpVtbl->Unlock(vb),"unlock trace");
    check(a->SetFVF(d,D3DFVF_XYZ|D3DFVF_DIFFUSE),"trace layout");
    D3DVIEWPORT9 viewport{1,2,32,31,0,1};
    check(a->SetViewport(d,&viewport),"trace viewport");
    for (UINT n:{16u,3u,9u}) trace.add(d,vb,1,n,n,16);
    trace.flush(d);
    rewind(sink);
    for (UINT n:{16u,3u,9u}) {
        char row[100]{},expected[100]{};
        sprintf_s(expected,"1,%u,%u,16,%016llx\n",n,n,lot::fingerprint(points,n,16));
        require(fgets(row,sizeof row,sink) && !strcmp(row,expected),"GPU position fingerprint mismatch");
    }
    D3DVIEWPORT9 after{};
    check(a->GetViewport(d,&after),"trace viewport check");
    require(!memcmp(&after,&viewport,sizeof viewport),"trace changed viewport");
}

// Run against the real stock material pairs without redistributing shader bytes.
// Simulate a depth-tested translucent layer across the center and AO contact.
void blendLayer(IDirect3DDevice9* d,UINT width,UINT height,DWORD rgba,bool additive=false,
                IDirect3DPixelShader9* sky=nullptr) {
    auto a=d->lpVtbl;
    IDirect3DStateBlock9* saved=nullptr;
    check(a->CreateStateBlock(d,D3DSBT_ALL,&saved),"save particle state");
    Com<IDirect3DStateBlock9> hold(saved);
    check(a->SetVertexShader(d,nullptr),"particle VS");
    check(a->SetPixelShader(d,sky),"particle PS");
    check(a->SetFVF(d,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1),"particle layout");
    for (auto [key,value]:{std::pair{D3DRS_ZENABLE,1u},{D3DRS_ZWRITEENABLE,0u},
        {D3DRS_ALPHATESTENABLE,0u},{D3DRS_ALPHABLENDENABLE,1u},{D3DRS_LIGHTING,0u},
        {D3DRS_SRCBLEND,UINT(additive?D3DBLEND_ONE:D3DBLEND_SRCALPHA)},
        {D3DRS_DESTBLEND,UINT(additive?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA)}})
        check(a->SetRenderState(d,key,value),"particle state");
    for (auto key:{D3DTSS_COLOROP,D3DTSS_ALPHAOP})
        check(a->SetTextureStageState(d,0,key,D3DTOP_SELECTARG1),"particle op");
    for (auto key:{D3DTSS_COLORARG1,D3DTSS_ALPHAARG1})
        check(a->SetTextureStageState(d,0,key,D3DTA_DIFFUSE),"particle color");
    float x=width*.47f,y=height*.46f,r=width*.62f,b=height*.54f;
    const struct {float x,y,z,w; DWORD color;float u,v;} q[]={
        {x,y,0,1,rgba,0,0},{r,y,0,1,rgba,1,0},{x,b,0,1,rgba,0,1},{r,b,0,1,rgba,1,1}};
    check(a->DrawPrimitiveUP(d,D3DPT_TRIANGLESTRIP,2,q,sizeof q[0]),"particle");
    check(saved->lpVtbl->Apply(saved),"restore particle state");
}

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
        for(bool match:{false,true}) {
            // A single changed block outside the sample must prevent suppression.
            bytes[0]^=1;
            IDirect3DTexture9* tex=nullptr;
            check(a->CreateTexture(d,128,128,1,0,D3DFMT_DXT3,D3DPOOL_MANAGED,&tex,nullptr),"circle texture");
            Com<IDirect3DTexture9> ref(tex);
            D3DLOCKED_RECT r{};
            check(tex->lpVtbl->LockRect(tex,0,&r,nullptr,0),"circle lock");
            for(int i=0;i<32;++i) std::memcpy(static_cast<BYTE*>(r.pBits)+i*r.Pitch,bytes+512*i,512);
            check(tex->lpVtbl->UnlockRect(tex,0),"circle unlock");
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
    auto mock=GetModuleHandleW(L"LUGraphics.dll");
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

// Exercise the production hash policy with the original rigid brick shader pair.
// CMake verifies the FXO digest. No game shader bytes are shipped with the mod.
void test_bloom(IDirect3DDevice9* d, const wchar_t* path, bool enabled, bool debug, const wchar_t* basic, bool ao, int mask, int bench, bool gameplay) {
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
    // Stage zero uses diffuse only. Expose the earlier render texture to the trace.
    check(api->SetTexture(device, 0, reinterpret_cast<IDirect3DBaseTexture9*>(ui_texture)), "bind prior target");
    check(api->DrawPrimitiveUP(device, D3DPT_TRIANGLELIST, 1, white, sizeof(Vertex)), "white triangle");
    check(api->SetTexture(device, 0, nullptr), "release prior target");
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
    void (__cdecl* lightScene)(int)=nullptr;
    if (argc==10 && _wtoi(argv[8])>=17) {
        auto provider=LoadLibraryW(argv[9]);
        require(provider!=nullptr,"light mock");
        auto fn=GetProcAddress(provider,"SetFrontend");
        require(fn!=nullptr,"light scene switch");
        memcpy(&lightScene,&fn,sizeof lightScene);
    }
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
    bool frontendTest=argc==14 && !wcscmp(argv[9],L"--shadows") && argv[13][0]!=L'-';
    if (frontendTest) {
        auto mock=LoadLibraryW(argv[13]);
        require(mock && GetProcAddress(mock,"SetFrontend"),"load scene provider");
    }
    bool denseShadows=argc==14 && !wcscmp(argv[13],L"--dense");
    bool timeShadows=denseShadows || (argc==14 && !wcscmp(argv[13],L"--bench"));
    if (bench || timeShadows) { p.BackBufferWidth = 3840; p.BackBufferHeight = 2160; }
    p.BackBufferCount = 1; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.hDeviceWindow = window;
    p.Windowed = TRUE; p.EnableAutoDepthStencil = TRUE; p.AutoDepthStencilFormat = D3DFMT_D24S8;
    p.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* device = nullptr;
    check(factory->lpVtbl->CreateDevice(factory.get(), D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &device), "CreateDevice");
    const Com<IDirect3DDevice9> device_ref(device);
    if (argc==3 && !wcscmp(argv[2],L"reconstruct")) { reconstructionTest(device); return 0; }
    if (argc==3 && !wcscmp(argv[2],L"spatial")) { spatialTest(device); return 0; }
    if (argc==3 && !wcscmp(argv[2],L"trace")) { traceTest(device); return 0; }
    const auto samples = static_cast<unsigned>(_wtoi(argv[2]));
    if (argc==13 && !wcscmp(argv[9],L"--toggle")) {
        auto keys=reinterpret_cast<void(*)(bool,bool,int)>(GetProcAddress(module,"SetTestKeys"));
        require(keys!=nullptr,"mock keyboard");
        auto step=[&](bool active,bool ctrl,int key) {
            keys(active,ctrl,key);
            check(device->lpVtbl->Present(device,nullptr,nullptr,nullptr,nullptr),"toggle present");
        };
        auto verify=[&](bool vanilla) {
            // Read actual raster coverage and the stock circle on the same device.
            frame(device,vanilla ? 0 : samples,0,0);
            shadow_test(device,argv[3],argv[11],argv[12],vanilla ? 24 : 23,false,samples,false);
        };
        step(false,true,'0');
        verify(false);
        step(true,false,'0');
        verify(false);
        step(true,false,0);
        step(true,true,'0');
        verify(true); // holding across several presents must not toggle back
        step(true,false,0);
        check(device->lpVtbl->Reset(device,&p),"reset during vanilla");
        verify(true);
        step(true,true,'0');
        verify(false);
        return 0;
    }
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
        if ((argc==13 || frontendTest || timeShadows) && !wcscmp(argv[9],L"--shadows")) {
            shadow_test(device,argv[3],argv[11],argv[12],_wtoi(argv[10]),timeShadows,_wtoi(argv[2]),denseShadows);
            if(timeShadows) return 0;
            continue;
        }
        // Exercise character select -> gameplay -> character select with the same attached item.
        if (lightScene) lightScene((_wtoi(argv[8])==34 || _wtoi(argv[8])==35) && generation!=1);
        if (argc >= 6) test_bloom(device, argv[3], _wtoi(argv[4]) != 0, debug, argc >= 7 ? argv[6] : nullptr, argc >= 8 && _wtoi(argv[7]) != 0, argc >= 9 ? _wtoi(argv[8]) : 0, bench, generation==1);
        if (bench) return 0;
        if (debug) continue;
        for (unsigned i = 0; i < 5; ++i) frame(device, samples, generation, i);
    }
    if (samples && !debug) negative_controls(device);
    DestroyWindow(window);
    return 0;
}
