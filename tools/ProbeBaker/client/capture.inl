// Gamebryo camera columns are forward, up and right. Use D3D cube face
// order and up vectors, then reverse each scanline for D3D handedness.
struct View { const wchar_t* name; float rotation[9]; };
static constexpr View views[]={
    {L"px",{ 1,0, 0,  0,1,0,  0, 0, 1}},
    {L"nx",{-1,0, 0,  0,1,0,  0, 0,-1}},
    {L"py",{ 0,0,-1,  1,0,0,  0,-1, 0}},
    {L"ny",{ 0,0,-1, -1,0,0,  0, 1, 0}},
    {L"pz",{ 0,0,-1,  0,1,0,  1, 0, 0}},
    {L"nz",{ 0,0, 1,  0,1,0, -1, 0, 0}},
};
static bool readFace(IDirect3DDevice9* d,IDirect3DSurface9* rt,probe::Face& pixels) {
    D3DSURFACE_DESC desc{};
    if (FAILED(rt->lpVtbl->GetDesc(rt,&desc))) return false;
    if (logFile) fprintf(logFile,"format=%u samples=%u\n",desc.Format,desc.MultiSampleType);
    if (desc.Width!=128 || desc.Height!=128 || (desc.Format!=D3DFMT_A8R8G8B8 && desc.Format!=D3DFMT_X8R8G8B8)) return false;
    IDirect3DSurface9* raw=nullptr;
    auto api=d->lpVtbl;
    if (FAILED(api->CreateOffscreenPlainSurface(d,128,128,desc.Format,D3DPOOL_SYSTEMMEM,&raw,nullptr))) return false;
    Com<IDirect3DSurface9> cpu(raw);
    if (FAILED(api->GetRenderTargetData(d,rt,raw))) return false;
    D3DLOCKED_RECT bits{};
    if (FAILED(raw->lpVtbl->LockRect(raw,&bits,nullptr,D3DLOCK_READONLY))) return false;
    for (int y=0;y<128;++y) {
        auto row=reinterpret_cast<const DWORD*>(static_cast<BYTE*>(bits.pBits)+y*bits.Pitch);
        std::reverse_copy(row,row+128,pixels.data()+y*128);
    }
    raw->lpVtbl->UnlockRect(raw);
    unsigned changed=0;
    for (auto& pixel:pixels) {
        pixel|=0xff000000;
        if (pixel!=pixels[0]) ++changed;
    }
    if (logFile) fprintf(logFile,"pixels unlike top left=%u\n",changed);
    return true;
}

struct Counts {
    ShaderCache<IDirect3DPixelShader9> pixels;
    ShaderCache<IDirect3DVertexShader9> vertices;
    unsigned terrain{},sky{};
};
static thread_local Counts* counts;

static thread_local Counts gameplay;

static void checkView();
static bool skipDraw(D3DPRIMITIVETYPE type=D3DPT_POINTLIST, UINT vertices=0, UINT count=0) noexcept {
    ++draws;
    checkView();
    try {
        IDirect3DPixelShader9* ps=nullptr;
        IDirect3DVertexShader9* vs=nullptr;
        device->lpVtbl->GetPixelShader(device,&ps);
        auto pixel=counts->pixels.identify(ps);
        device->lpVtbl->GetVertexShader(device,&vs);
        ReplayMaterial material{pixel,counts->vertices.identify(vs),-1,-1,Caster::other,false};
        // The login animation and equipped characters must not bake themselves
        // into the lighting. Leave unknown environment programs untouched.
        if (counts==&gameplay) {
            auto api=device->lpVtbl;
            DWORD blend=0,write=1,dest=0;
            // Native property skies are drawn after the first transparent pass.
            // Reject additive effects without dropping the rest of that pass.
            if (SUCCEEDED(api->GetRenderState(device,D3DRS_ALPHABLENDENABLE,&blend)) && blend &&
                SUCCEEDED(api->GetRenderState(device,D3DRS_ZWRITEENABLE,&write)) && !write &&
                SUCCEEDED(api->GetRenderState(device,D3DRS_DESTBLEND,&dest))) {
                if (dest==D3DBLEND_ONE && pixel!="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777")
                    return true;
            }
            auto m=lookupMaterial(pixel,material.vs);
            if (m && m->caster!=Caster::other) return true;
            if (m && m->world_normal && (type==D3DPT_TRIANGLELIST || type==D3DPT_TRIANGLESTRIP)) {
                bool hair=pixel=="3cb1e0994afff5c4ea912f6544f6234c386069cf4a97e4dd9fa22d02515a0de6" &&
                    material.vs=="8d9736fa025dc87c8f19a01aa255d1cd8c8dbf62bb2e41bd95d2ce065660022a";
                auto role=rigidRole(type==D3DPT_TRIANGLESTRIP,vertices,count,hair);
                if (role==Rigid::body || role==Rigid::gear) return true;
            }
        }
        if (material.terrainSurface) ++counts->terrain;
        if (pixel=="5dcc443b46f8b7a58124edc43c27ac437a5cae5021612fba9ada6288b2cdd777") ++counts->sky;
    } catch (const std::bad_alloc&) {}
    return false;
}

struct Ref {
    BYTE* ptr;
    explicit Ref(BYTE* p):ptr(p) {
        if (ptr) InterlockedIncrement(reinterpret_cast<LONG*>(ptr+4));
    }
    ~Ref() {
        if (ptr && !InterlockedDecrement(reinterpret_cast<LONG*>(ptr+4)))
            reinterpret_cast<void (__thiscall*)(BYTE*)>((*reinterpret_cast<void***>(ptr))[1])(ptr);
    }
};

// Included inside lu::face in the research build only. Render through LU's
// ordinary camera and frame, with the native player still in the world.
struct Bake {
    std::wstring root,key;
    unsigned seq{},face{},frames{};
    int scene{};
    ULONGLONG began{};
    probe::Position pos{};
    bool running{},sample{},copied{},verified{};
    float aspect{};
    probe::Face pixels{};
};
static thread_local Bake bake;

// At finish_scene the device can already contain a UI projection. Check a
// perspective draw while LU still has its gameplay matrices installed.
static void checkView() {
    if (!bake.sample || bake.verified || !device) return;
    D3DMATRIX p{},v{};
    auto api=device->lpVtbl;
    if (FAILED(api->GetTransform(device,D3DTS_PROJECTION,&p)) || p._34!=1 || p._44!=0 ||
        FAILED(api->GetTransform(device,D3DTS_VIEW,&v))) return;
    const auto& r=views[bake.face].rotation;
    auto& eye=bake.pos;
    auto nearValue=[](float a,float b) {return std::abs(a-b)<0.0001f;};
    if (!nearValue(p._11*bake.aspect,1) || !nearValue(p._22,1) ||
        !nearValue(p._31,0) || !nearValue(p._32,0)) return;
    for (int i=0;i<3;++i) {
        if (!nearValue(v.m[i][2],r[3*i]) || !nearValue(v.m[i][1],r[3*i+1]) ||
            !nearValue(v.m[i][0],r[3*i+2])) return;
        float offset=v.m[3][i];
        for (int j=0;j<3;++j) offset+=eye[j]*v.m[j][i];
        if (!nearValue(offset,0)) return;
    }
    bake.verified=true;
    if (logFile) fprintf(logFile,"verified projection %.5f %.5f forward %.4f %.4f %.4f\n",
        p._11,p._22,v._13,v._23,v._33);
}

static bool validScene() {
    auto s=environment::snapshot();
    return !s.stream.mask && s.stream.eventScene==bake.scene && s.section()==bake.key;
}
static void complete(const char* message) {
    bake.running=false;
    const auto name=bake.root+L"capture-"+std::to_wstring(bake.seq);
    FILE* f=nullptr;
    if (!_wfopen_s(&f,(name+L".tmp").c_str(),L"w")) {
        fprintf(f,"%s\n",message);
        fclose(f);
        MoveFileW((name+L".tmp").c_str(),(name+L".done").c_str());
    }
}
static void pollBake() {
    static ULONGLONG next;
    auto now=GetTickCount64();
    if (now<next) return;
    next=now+100;
    wchar_t path[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"LU_BAKER_RUN",path,MAX_PATH);
    if (!n || n>=MAX_PATH-40) return;
    bake.root=std::wstring(path)+L"\\";
    FILE* f=nullptr;
    if (_wfopen_s(&f,(bake.root+L"capture").c_str(),L"r")) return;
    unsigned seq=0;
    wchar_t key[96]{};
    auto& p=bake.pos;
    int fields=fscanf_s(f,"%u %95ls %d %f %f %f",&seq,key,96u,&bake.scene,&p[0],&p[1],&p[2]);
    fclose(f);
    if (fields!=6 || seq<=bake.seq) return;
    bake.seq=seq;
    bake.key=key;
    std::replace(bake.key.begin(),bake.key.end(),L'|',L' ');
    bake.face=bake.frames=0;
    bake.began=now;
    bake.running=true;
    if (logFile) fprintf(logFile,"requested %u %ls scene=%d\n",seq,key,bake.scene);
    for (auto v:p) if (!(std::abs(v)<4096)) complete("bad lens");
}

// Resolve the entire multisampled target before cropping. D3D9 does not
// support a stretched partial resolve. Retain the existing cube handedness.
bool awaitingSky() {
    return bake.sample && bake.verified && !bake.copied && gameplay.sky;
}

void bakeScene(IDirect3DDevice9* d,IDirect3DSurface9* color) {
    if (!bake.sample || bake.copied || d!=device || !draws) return;
    D3DSURFACE_DESC desc{};
    if (FAILED(color->lpVtbl->GetDesc(color,&desc)) || desc.Width<desc.Height || desc.Height<128) return;
    auto api=d->lpVtbl;
    auto target=[&](UINT w,UINT h,Com<IDirect3DSurface9>& out) {
        IDirect3DSurface9* raw=nullptr;
        if (FAILED(api->CreateRenderTarget(d,w,h,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&raw,nullptr))) return false;
        out.reset(raw);
        return true;
    };
    Com<IDirect3DSurface9> full,square;
    if (desc.MultiSampleType) {
        if (!target(desc.Width,desc.Height,full) ||
            FAILED(api->StretchRect(d,color,nullptr,full.get(),nullptr,D3DTEXF_NONE))) return;
        color=full.get();
    }
    LONG start=LONG(desc.Width-desc.Height)/2,h=LONG(desc.Height);
    RECT crop{start,0,start+h,h};
    // A single bilinear resize from 1440 to 128 samples only four source
    // texels per output pixel. Filter successive levels before readback.
    for (UINT edge:{1024u,512u,256u,128u}) {
        if (edge>128 && edge>=desc.Height) continue;
        Com<IDirect3DSurface9> next;
        if (!target(edge,edge,next) ||
            FAILED(api->StretchRect(d,color,square?nullptr:&crop,next.get(),nullptr,D3DTEXF_LINEAR))) return;
        square=std::move(next);
        color=square.get();
    }
    bake.copied=readFace(d,square.get(),bake.pixels);
    if (logFile) fprintf(logFile,"readback %ux%u msaa=%u draws=%u terrain=%u sky=%u copied=%d\n",
        desc.Width,desc.Height,desc.MultiSampleType,draws,gameplay.terrain,gameplay.sky,bake.copied);
}

static unsigned bakeFrame(BYTE* owner,float time,float dt) {
    if (!bake.running) pollBake();
    if (!bake.running) return original(owner,nullptr,time,dt);
    auto base=clientBase();
    auto manager=*reinterpret_cast<BYTE**>(owner+0x64);
    auto game=manager?*reinterpret_cast<BYTE**>(manager+0x74):nullptr;
    auto a=device->lpVtbl;
    IDirect3DSurface9* back=nullptr;
    D3DSURFACE_DESC desc{};
    if (base && game && SUCCEEDED(a->GetBackBuffer(device,0,0,D3DBACKBUFFER_TYPE_MONO,&back))) {
        back->lpVtbl->GetDesc(back,&desc);
        back->lpVtbl->Release(back);
    }
    if (!desc.Height || desc.Width<desc.Height || a->TestCooperativeLevel(device)!=D3D_OK || !validScene()) {
        complete("invalid device, camera or environment");
        return original(owner,nullptr,time,dt);
    }
    Ref keep(game);
    auto& view=views[bake.face];
    float saved[13],frustum[7];
    memcpy(saved,game+0x2c,sizeof saved);
    memcpy(frustum,game+0xec,sizeof frustum);
    if (!bake.frames && logFile) fprintf(logFile,"face=%ls initial eye=%.3f %.3f %.3f frustum=%.3f %.3f %.3f %.3f %.3f %.3f\n",
        view.name,saved[9],saved[10],saved[11],frustum[0],frustum[1],frustum[2],frustum[3],frustum[4],frustum[5]);
    auto apply=[&](float* pose,float* projection) {
        memcpy(game+0x2c,pose,sizeof saved);
        reinterpret_cast<void (__fastcall*)(void*,float*)>(base+0xd39370)(game,projection);
        reinterpret_cast<void (__thiscall*)(void*,float,int)>(base+0xd66ca0)(game,0,1);
    };
    float pose[13]{};
    memcpy(pose,view.rotation,sizeof view.rotation);
    memcpy(pose+9,bake.pos.data(),12);
    pose[12]=1;
    float aspect=float(desc.Width)/desc.Height;
    float lens[]={-aspect,aspect,1,-1,0.5f,frustum[5],0};
    apply(pose,lens);
    counts=&gameplay;
    draws=gameplay.terrain=gameplay.sky=0;
    bake.copied=bake.verified=false;
    bake.aspect=aspect;
    bake.sample=++bake.frames>=4 && GetTickCount64()-bake.began>=500;
    auto result=original(owner,nullptr,time,dt);
    counts=nullptr;
    bool intact=*reinterpret_cast<BYTE**>(manager+0x74)==game &&
        !memcmp(game+0x60,pose,sizeof pose) && !memcmp(game+0xec,lens,16);
    if (bake.sample && logFile) {
        auto p=reinterpret_cast<float*>(game+0x60);
        auto f=reinterpret_cast<float*>(game+0xec);
        fprintf(logFile,"actual %ls eye=%.3f %.3f %.3f extents=%.4f %.4f %.4f %.4f frames=%u intact=%d draws=%u\n",
                view.name,p[9],p[10],p[11],f[0],f[1],f[2],f[3],bake.frames,intact,draws);
    }
    apply(saved,frustum);
    bool sampled=bake.sample;
    bake.sample=false;
    if (!intact || !validScene()) complete("pose or scene changed");
    else if (sampled && !bake.verified) complete("missing gameplay projection");
    else if (sampled && !bake.copied) complete("readback failed");
    else if (sampled) {
        auto name=L"cube-"+std::to_wstring(bake.seq);
        if (!probe::writeFace(bake.root,name,view.name,bake.pixels)) complete("write failed");
        else if (++bake.face==6) complete("ok");
        else {
            bake.began=GetTickCount64();
            bake.frames=0;
        }
    }
    return result;
}
