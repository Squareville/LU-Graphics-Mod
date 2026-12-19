#include "../src/lighting_passes.h"
#include "../src/probe_cube.h"
#include "../src/probe_pack.h"
#include "../src/visibility.h"
#include "../shared/rigid_trace.h"
#include <cstdio>
#include <cstdlib>

using namespace lu;
static void check(bool ok,const char* label) {
    if (!ok) { std::fprintf(stderr,"%s\n",label); std::exit(1); }
}

int wmain() {
    D3DMATRIX view{},clip{};
    view._11=view._22=view._33=view._44=1;
    clip=view;
    float sphere[]{0,0,.5f,.25f};
    check(overlapsView(sphere,view,clip)==1,"inside orthographic shadow");
    sphere[0]=1.25f;
    check(overlapsView(sphere,view,clip)==1,"touching edge");
    sphere[0]=1.3f;
    check(overlapsView(sphere,view,clip)==0,"outside shadow");
    view._41=-1.3f;
    sphere[2]=-.3f;
    check(overlapsView(sphere,view,clip)==0,"D3D near plane");
    sphere[2]=1.3f;
    check(overlapsView(sphere,view,clip)==0,"D3D far plane");
    clip._34=1; clip._44=0; clip._33=1.1f; clip._43=-1.1f;
    sphere[2]=2; sphere[0]=3.6f;
    check(overlapsView(sphere,view,clip)==1,"sphere overlaps sloped perspective plane");
    view._41=0;
    check(overlapsView(sphere,view,clip)==0,"outside gameplay frustum");
    sphere[3]=0;
    check(overlapsView(sphere,view,clip)==-1,"unknown bounds");
    lot::Visibility box{};
    box.mesh={1,3964,991,&view,&clip,36,0};
    using lot::Pass;
    lot::Opacity opacity{};
    check(lot::predict(opacity)==Pass::unknown,"property read failed");
    opacity.valid=true;
    check(lot::predict(opacity)==Pass::opaque,"absent optional attributes");
    opacity.local.alpha=0xed;
    opacity.local.material=1.f;
    check(lot::predict(opacity)==Pass::opaque,"canister base");
    opacity.local.material=.7438f;
    check(lot::predict(opacity)==Pass::blend,"canister pipe");
    opacity.local.alpha|=0x200;
    check(lot::predict(opacity)==Pass::test,"test precedes material alpha");
    opacity.fade=.99999f;
    check(lot::predict(opacity)==Pass::test,"native fade boundary");
    opacity.fade=.5f;
    check(lot::predict(opacity)==Pass::blend,"fade precedes test");
    opacity.fade=1.f;
    opacity.local={};
    opacity.brick=.7f;
    opacity.resolved.alpha=0x200;
    check(lot::predict(opacity)==Pass::opaque && lot::predict(opacity,true)==Pass::blend,"brick override");
    check(lot::observed(0,0,1,1)==Pass::opaque && lot::observed(1,0,0,1)==Pass::blend &&
          lot::observed(0,1,1,1)==Pass::test && lot::observed(0,0,0,1)==Pass::unknown &&
          lot::observed(1,1,1,1)==Pass::unknown && lot::observed(-1,0,1,1)==Pass::unknown,"GPU pass classification");
    lot::RigidSample sample{};
    sample.visibility=box;
    sample.streams=sample.ranges=1;
    sample.total=991;
    sample.indexBytes=918*6;
    sample.range={4,0,0,991,0,918,0,36};
    auto valid=[&](const uint16_t* lengths=nullptr) {return !strcmp(lot::validateRanges(sample,lengths),"ok");};
    check(valid(),"mailbox triangle list");
    sample.indexBytes--;
    check(!valid(),"truncated index buffer");
    sample.indexBytes=20;
    sample.range.type=5;
    sample.range.primitives=6;
    sample.ranges=2;
    uint16_t lengths[]{4,6};
    check(valid(lengths) && !valid(),"strip array required");
    lengths[0]=1;
    check(!valid(lengths),"short strip");
    lengths[0]=3;
    check(!valid(lengths),"strip total mismatch");
    lengths[0]=4;
    std::vector<lot::Range> parts;
    lot::ranges(&parts,[](void* ctx,const lot::RigidSample& item) {
        static_cast<std::vector<lot::Range>*>(ctx)->push_back(item.range);
    },sample,lengths);
    check(parts.size()==2 && parts[0].start==0 && parts[0].primitives==2 &&
          parts[1].start==4 && parts[1].primitives==4,"independent strip offsets");
    sample.ranges=1;
    check(valid(),"one strip");
    sample.skin=true;
    check(!valid(),"ignore skinned");
    sample.skin=false;
    sample.total++;
    check(!valid(),"partial active vertices");
    box.activeChild=box.lodChild=0;
    check(mailboxCandidate(box,0,1,false),"offscreen mailbox");
    check(!mailboxCandidate(box,1,1,false) && !mailboxCandidate(box,0,1,true),"avoid duplicates");
    check(!mailboxCandidate(box,-1,1,false) && !mailboxCandidate(box,0,0,false) &&
          !mailboxCandidate(box,0,-1,false),"require known shadow overlap");
    box.activeChild=1;
    check(!mailboxCandidate(box,0,1,false),"inactive detail");
    box.activeChild=0;
    box.hiddenAncestor=1;
    check(!mailboxCandidate(box,0,1,false),"hidden branch");
    box.hiddenAncestor=-1;
    box.flags=1;
    check(!mailboxCandidate(box,0,1,false),"hidden mesh");
    box.flags=0;
    box.mesh.vb=nullptr;
    check(!mailboxCandidate(box,0,1,false),"missing geometry");
    lot::Transform pose{{{0,0,1},{0,1,0},{-1,0,0}},{4,5,6},2};
    D3DMATRIX model{};
    check(mailboxWorld(pose,model) && model._13==-2 && model._31==2 &&
          model._41==4 && model._42==5 && model._43==6 && model._44==1,"NiTransform to D3D");
    pose.scale=0;
    check(!mailboxWorld(pose,model),"degenerate scale");
    auto data=std::make_unique<probe::Cube>();
    auto& source=*data;
    wchar_t temp[MAX_PATH]{};
    check(GetTempPathW(MAX_PATH,temp)>0,"temporary path");
    auto dir=std::wstring(temp)+L"lu-probe-"+std::to_wstring(GetCurrentProcessId())+L"\\";
    check(CreateDirectoryW(dir.c_str(),nullptr),"capture directory");
    auto file=dir+L"1100.SEN_Camp-px.bmp";
    check(probe::writeFace(dir,L"1100.SEN_Camp",L"px",source[0]),"initial face");
    source[0][0]=0xff12abcd;
    check(probe::writeFace(dir,L"1100.SEN_Camp",L"px",source[0]),"replace face");
    FILE* image=nullptr;
    DWORD pixelValue=0;
    check(!_wfopen_s(&image,file.c_str(),L"rb") && !fseek(image,54,SEEK_SET) &&
          fread(&pixelValue,4,1,image)==1 && pixelValue==source[0][0],"latest pixel");
    fclose(image);
    check(!probe::writeFace(dir,L"1100.bad/name",L"px",source[0]),"invalid section");
    check(DeleteFileW(file.c_str()) && RemoveDirectoryW(dir.c_str()),"single file after recapture");
    source[0].fill(0xff000000);
    probe::FaceStats dark(source[0]);
    check(dark.black==source[0].size() && dark.mean==0,"black capture");
    source[0][3]=0;
    check(probe::FaceStats(source[0]).hash==dark.hash,"ignore alpha");
    source[0][3]=0xff000001;
    check(probe::FaceStats(source[0]).hash!=dark.hash,"single pixel changed");
    source[0].fill(0xffffffff);
    check(probe::FaceStats(source[0]).mean==255,"white capture");
    check(probe::historyName(0)==probe::historyName(12) && probe::historyName(0)!=probe::historyName(11),
          "bounded probe history");
    probe::Streaming stream;
    check(stream.loaded()==-1,"missing scene stays unknown");
    stream.pending=4;
    check(stream.loaded()==0,"streaming");
    stream.pending=0;
    check(stream.loaded()==1,"pending queue drained");
    auto& cache=probe::cache;
    cache.select({});
    check(cache.selected==L"FrontEnd","front end key");
    check(probe::Scene{1200,"Group4",1,11}.section()==L"1200.Scene11" &&
          probe::Scene{1200,"Group4",1,12}.section()==L"1200.Scene12" &&
          probe::Scene{1200,"Group4"}.section()==L"1200.Group4","shared environment scene overrides");
    check(probe::parsePosition(L" 202, 276,-599 ")==probe::Position{202,276,-599},"authored position");
    check(probe::parsePosition(L"0,0,0")==probe::Position{},"explicit origin");
    for (auto invalid:{L"",L"nan,1,2",L"1,2",L"1,2,3,4"})
        check(!probe::parsePosition(invalid),"invalid position disables probe");
    for (unsigned i=0;i<6;++i)
        for (unsigned y=0;y<128;++y)
            for (unsigned x=0;x<128;++x)
                source[i][y*128+x]=(i<<16)|(y<<8)|x;
    for (unsigned i=0;i<6;++i)
        for (unsigned y=0;y<128;++y)
            for (unsigned x=0;x<128;++x)
                check(probe::sample(source,probe::direction(i,(x+.5f)/64-1,(y+.5f)/64-1))==
                    source[i][y*128+x],"cube direction");
    auto gainBelow=[](float degrees) {
        return probe::hemisphereGain(-std::sin(degrees*std::numbers::pi_v<float>/180));
    };
    check(gainBelow(-45)==1 && gainBelow(0)==1 && gainBelow(20)<1e-6f && gainBelow(90)==0,
          "probe cutoff at 20 degrees below horizon");
    check(std::abs(gainBelow(5)-.84f)<.01f && std::abs(gainBelow(10)-.49f)<.01f &&
          std::abs(gainBelow(15)-.15f)<.01f,"smooth probe falloff");
    for (auto& face:source) face.fill(0xffffffff);
    probe::shadeLowerHemisphere(source);
    check(source[2][64*128+64]==0xffffffff && source[3][64*128+64]==0xff000000,
          "upper and lower poles");
    for (unsigned f:{0u,1u,4u,5u}) {
        check(source[f][63*128+64]==0xffffffff && source[f][64*128+64]==0xffffffff,
              "continuous horizon");
        auto mid=source[f][75*128+64]&255;
        check(mid>=175 && mid<=178 && source[f][127*128+64]==0xff000000,
              "gamma 2 falloff on each side face");
    }
    for (auto& face:source) face.fill(0xff000000);
    source[5].fill(0xffff0000);
    source[0].fill(0xff00ff00);
    auto module=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(module,"Direct3DCreate9"));
    check(create!=nullptr,"D3D9");
    Com<IDirect3D9> factory(create(D3D_SDK_VERSION));
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE;
    pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,17,17,nullptr,nullptr,nullptr,nullptr);
    IDirect3DDevice9* d=nullptr;
    check(factory && SUCCEEDED(factory->lpVtbl->CreateDevice(factory.get(),0,D3DDEVTYPE_HAL,
        pp.hDeviceWindow,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&d)),"device");
    Com<IDirect3DDevice9> device(d);
    auto a=d->lpVtbl;
    GeometryReplay geo;
    geo.width=geo.height=17;
    geo.view._11=geo.view._22=geo.view._33=geo.projection._11=geo.projection._22=1;
    LightingSettings settings;
    settings.ssr.environment=true;
    settings.ssr.environmentStrength=1;
    LightingTargets t;
    TextureTarget color;
    for (auto target:{&t.linear,&t.depth,&t.raw,&color,&t.rim})
        check(SUCCEEDED(create_texture_target(d,17,17,*target,D3DFMT_A8R8G8B8)),"surface");
    IDirect3DSurface9 *z=nullptr,*read=nullptr;
    check(SUCCEEDED(a->CreateDepthStencilSurface(d,17,17,D3DFMT_D24S8,D3DMULTISAMPLE_NONE,0,FALSE,&z,nullptr)),"depth");
    Com<IDirect3DSurface9> ds(z);
    check(SUCCEEDED(a->CreateOffscreenPlainSurface(d,17,17,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr)),"readback");
    Com<IDirect3DSurface9> cpu(read);
    ReflectionPass pass;
    LightingFrame frame{d,color.surface.get(),z,geo,t,settings,{}};
    check(frame.needsRim(),"GTAO rim target");
    for (auto mode:{RenderView::skipGtao,RenderView::environment,RenderView::ssr,RenderView::coverage}) {
        frame.selection.mode=mode;
        check(!frame.needsRim(),"unneeded rim target");
    }
    frame.selection={};
    Com<IDirect3DCubeTexture9> cube;
    {
        auto bytes=std::make_unique<probe::Packed>();
        memcpy(bytes->data(),probe::dds::header.data(),128);
        for (size_t index=128;index<bytes->size();++index) (*bytes)[index]=BYTE(index%251);
        check(!probe::dds::valid(bytes->data(),bytes->size()-1),"truncated packed cube");
        (*bytes)[84]=0;
        check(!probe::uploadPacked(d,*bytes,cube) && !cube,"reject unknown compression");
        (*bytes)[84]='D';
        check(probe::uploadPacked(d,*bytes,cube) && cube,"packed upload");
        size_t index=128;
        auto raw=cube.get();
        for (unsigned face=0;face<6;++face) for (unsigned mip=0;mip<8;++mip) {
            auto f=D3DCUBEMAP_FACES(face);
            D3DLOCKED_RECT bits{};
            check(SUCCEEDED(raw->lpVtbl->LockRect(raw,f,mip,&bits,nullptr,D3DLOCK_READONLY)),"lock packed face");
            auto blocks=probe::dds::blocks(mip);
            for (unsigned y=0;y<blocks;++y) {
                check(!memcmp(bytes->data()+index,static_cast<BYTE*>(bits.pBits)+y*bits.Pitch,8*blocks),"BC1 row order");
                index+=8*blocks;
            }
            raw->lpVtbl->UnlockRect(raw,f,mip);
        }
        check(index==bytes->size(),"entire BC1 chain");
        cube.reset();
    }
    check(probe::upload(d,source,cube),"upload");
    cache.publish(std::move(cube));
    check(pass.prepareEnvironment(d),"prepare reflections");
    for (auto target:{&t.visibility,&pass.targets.reflections,&pass.targets.hitDistance})
        check(SUCCEEDED(create_texture_target(d,17,17,*target,D3DFMT_A8R8G8B8)),"reflection inputs");
    float params[]{0,0,0,0,0,0,1.f/17,1.f/17,0,0,0,0,1,1,0,0};
    bool trace=false;
    auto pixel=[&](DWORD mask) {
        for (auto& target:{&t.linear,&t.depth,&t.raw,&color})
            check(SUCCEEDED(a->ColorFill(d,target->surface.get(),nullptr,
                target==&color ? 0x7f202020 : target==&t.raw ? mask : 0xff808080)),"fill");
        check(SUCCEEDED(a->SetDepthStencilSurface(d,z)) &&
              SUCCEEDED(a->Clear(d,0,nullptr,D3DCLEAR_ZBUFFER,0,1,0)),"clear");
        check(SUCCEEDED(a->BeginScene(d)) && SUCCEEDED(pass.environment(frame,trace ? params : nullptr)) &&
              SUCCEEDED(a->EndScene(d)),"environment pass");
        for (unsigned i=0;i<12;++i) a->SetTexture(d,i,nullptr);
        check(SUCCEEDED(a->GetRenderTargetData(d,color.surface.get(),read)),"copy");
        D3DLOCKED_RECT lock{};
        check(SUCCEEDED(read->lpVtbl->LockRect(read,&lock,nullptr,D3DLOCK_READONLY)),"lock");
        DWORD rgb=reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits)+8*lock.Pitch)[8];
        read->lpVtbl->UnlockRect(read);
        std::printf("%08lx -> %08lx\n",mask,rgb);
        return rgb;
    };
    check(pixel(0x00ffff00)==0x7f202020,"masked surface");
    auto plastic=pixel(0x00ffffff);
    check((plastic&0xff00ffff)==0x7f002020 && ((plastic>>16)&255)>=59 && ((plastic>>16)&255)<=61,"plastic F0");
    auto maskFor=[&](Group group,Metal metal=Metal::none) {
        return (DWORD(reflectionMaskAlpha(metal,group,settings.ssr)*255+.5f)<<24)|0xffffff;
    };
    settings.ssr.charactersOnly=true;
    auto scenery=maskFor(Group::other);
    check(pixel(scenery)==0x7f202020 && pixel(maskFor(Group::vehicles,Metal::polished2))==0x7f202020 &&
          pixel(maskFor(Group::misc,Metal::brushed4))==0x7f202020,"no scenery probe without SSR");
    check(pixel(maskFor(Group::characters))!=0x7f202020,"character probe without shadows");
    settings.ssr.charactersOnly=false;
    check(maskFor(Group::other)==maskFor(Group::characters),"unrestricted probes");
    settings.ssr.charactersOnly=true;
    trace=true;
    auto hit=[&](DWORD value) {
        check(SUCCEEDED(a->ColorFill(d,pass.targets.reflections.surface.get(),nullptr,value)),"hit");
        return pixel(0x00ffffff);
    };
    check(hit(0)==plastic,"miss uses probe");
    check(pixel(scenery)==0x7f202020,"scenery miss stays dark");
    auto blue=hit(0xff0000ff);
    settings.ssr.grazing=settings.ssr.strength=1;
    // Head-on SSR mixes 20% blue with 80% of the original gray.
    check(pixel(scenery)==0x7f1a1a4d,"scenery hit uses standard SSR");
    frame.selection.mode=RenderView::environment;
    check((pixel(scenery)&0xffffff)==0,"isolated probes exclude scenery");
    frame.selection.mode=RenderView::normal;
    check((blue&255)==((plastic>>16)&255) && ((blue>>16)&255)==32,"hit replaces probe");
    settings.ssr.environmentStrength=.2f;
    check(hit(0xff0000ff)==blue,"probe gain leaves SSR unchanged");
    check(hit(0)==0x7f272020,"subtle additive fallback");
    settings.ssr.environmentStrength=1;
    auto mix=hit(0x80000080);
    check((mix&255)>45 && (mix&255)<50 && ((mix>>16)&255)>45 && ((mix>>16)&255)<50,"confidence blend");
    trace=false;
    settings.gtao.enabled=true;
    settings.gtao.strength=1;
    check(SUCCEEDED(a->ColorFill(d,t.visibility.surface.get(),nullptr,0)),"occluded");
    check(pixel(0x00ffffff)==0x7f202020,"indirect occlusion");
    check(SUCCEEDED(a->ColorFill(d,t.rim.surface.get(),nullptr,0xffffffff)),"bright rim");
    check(pixel(0x00ffffff)==0x7f202020,"reflection pass leaves native lighting intact");
    settings.gtao.enabled=false;
    check((pixel(0x80ffffff)>>16&255)>200,"polished metal");
    check((pixel(0xe4ffffff)>>16&255)<150,"rough metal");
    geo.view._11=geo.view._33=0;
    geo.view._31=1;
    geo.view._13=-1;
    check((pixel(0x00ffffff)&0xffffff)==0x203c20,"rotated view");
    frame.selection.mode=RenderView::environment;
    check((pixel(0x00ffffff)&0xffffff)==0x003300,"isolated reflection");
    check(!(pixel(0x00ffff00)&0xffffff),"isolated background");
    frame.selection.mode=RenderView::normal;
    settings.ssr.environmentStrength=0;
    check(pixel(0x00ffffff)==0x7f202020,"zero strength");
    cache.select({1200,"Group4"});
    check(cache.cubes.empty() && !cache.current && cache.selected==L"1200.Group4","world change");
    check(probe::upload(d,source,cube),"world upload");
    cache.publish(std::move(cube));
    auto first=cache.current;
    cache.select({1200,"Group7 1",.5f});
    check(cache.previous==first && !cache.current && cache.blend==.5f,"native transition");
    source[0].fill(0xff0000ff);
    check(probe::upload(d,source,cube),"second environment");
    cache.publish(std::move(cube));
    settings.ssr.environmentStrength=1;
    check((pixel(0x00ffffff)&0xffffff)==0x203030,"probe blend");
    cache.select({1200,"Group4"});
    check(cache.current==first && !cache.previous,"cached return");
    cache.select({1200,"Unknown",.3f});
    cache.setOrigin(std::nullopt);
    check(!cache.origin && !cache.current && !cache.previous && !pass.prepareEnvironment(d),"no stale probe");
    cache.select({1200,"Group4",.5f});
    cache.setOrigin(probe::Position{});
    check(cache.origin && cache.current==first && !cache.previous,"return from unconfigured scene");
    cache.setOrigin(std::nullopt);
    check(!cache.current && !cache.cubes.contains(cache.selected),"removed position on reload");
    cache.select({});
    check(cache.cubes.empty(),"unload");
    check(!pass.prepareEnvironment(d),"missing probe");
}
