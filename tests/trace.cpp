#include "fixture.h"
#include "trace_vertices.h"
#include "geometry.h"
#include "settings.h"

namespace fixture {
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
        lu::GeometryReplay frame;
        frame.catalog=&catalog;
        frame.states.resize(4);
        frame.draws.resize(4);
        for (int i=0;i<4;++i) {
            vb->lpVtbl->AddRef(vb);
            frame.states[i].vb.reset(vb);
            frame.states[i].stride=16;
            frame.draws[i].vertex_count=i<2 ? 16 : 16+i;
        }
        lu::matchOwners(frame,[](void* ctx,lot::Report emit,lot::Stats*) {
            auto v=static_cast<lu::GeometryReplay*>(ctx)->states[0].vb.get();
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
        require(frame.pending(true) && !frame.pending(),"caster-only replay");
        frame.receivers=true;
        require(frame.pending(),"receiver replay");
        frame.failed=true;
        require(!frame.pending(true) && !frame.pending(),"discard incomplete replay");
        frame.clear();
        require(!frame.pending(true) && !frame.pending() && frame.states.empty() &&
                frame.draws.empty() && !frame.failed,"reset geometry for next scene");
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
} // namespace fixture
