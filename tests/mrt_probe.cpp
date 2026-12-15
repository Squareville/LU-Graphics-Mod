#include <windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cmath>
#include <DirectXPackedVector.h>
#include <bit>
#include <initializer_list>
#include <cstring>
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { HRESULT hr_=(x); if(FAILED(hr_)){printf("line %d error %08lx\n",__LINE__,hr_);return false;} } while(0)
// Reuse the indexed geometry: triangle 0 fills the viewport, triangle 1
// covers part of it. First populate native depth, then replay at EQUAL.
bool receiverProbe(IDirect3DDevice9* d,int count,IDirect3DSurface9* target,
                   IDirect3DSurface9* depth,IDirect3DSurface9* single,IDirect3DSurface9* read,
                   IDirect3DSurface9* back,bool fp16) {
    const char ps[]=R"(
        float4 face:register(c0); // view normal, base brightness
        float4 mode:register(c1);
        float4 main():COLOR0 {
            float nDotL=saturate(-face.z);
            float2 oct=face.xy/dot(abs(face.xyz),float3(1,1,1))*.5+.5;
            if(mode.x==0 || mode.x==4) return face.wwww;
            if(mode.x==5) return float4(0,0,0,.5*nDotL);
            if(mode.x==1) return face.wwww*(1-.5*nDotL);
            return float4(1,oct,nDotL);
        })";
    ComPtr<ID3DBlob> code;
    CHECK(D3DCompile(ps,sizeof(ps)-1,nullptr,nullptr,nullptr,"main","ps_3_0",0,0,&code,nullptr));
    ComPtr<IDirect3DPixelShader9> shader;
    CHECK(d->CreatePixelShader((DWORD*)code->GetBufferPointer(),&shader));
    CHECK(d->SetPixelShader(shader.Get()));
    CHECK(d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE));
    DWORD pixels[5][3]{};
    for(int pass=0;pass<5;++pass) {
        CHECK(d->SetRenderTarget(0,target));
        CHECK(d->SetDepthStencilSurface(depth));
        CHECK(d->SetRenderState(D3DRS_ZFUNC,pass?D3DCMP_EQUAL:D3DCMP_LESSEQUAL));
        CHECK(d->SetRenderState(D3DRS_ZWRITEENABLE,!pass));
        CHECK(d->Clear(0,nullptr,D3DCLEAR_TARGET|(pass?0:D3DCLEAR_ZBUFFER),0,1,0));
        float mode[]{float(pass),0,0,0};
        CHECK(d->SetPixelShaderConstantF(1,mode,1));
        CHECK(d->BeginScene());
        // Replay the far face last so a broken depth test cannot pass silently.
        // Omit the front face in pass 3 to test partial receiver coverage.
        for(int i=pass==3?0:1;i>=0;--i) {
            float face[]{i?0.f:1.f,0,i?-1.f:0.f,i?1.f:.4f};
            CHECK(d->SetPixelShaderConstantF(0,face,1));
            CHECK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,6,i*3,1));
        }
        if(pass==4) {
            // Use constant full visibility loss for both faces to isolate
            // sample ownership from the separate shadow-map lookup.
            mode[0]=5;
            CHECK(d->SetPixelShaderConstantF(1,mode,1));
            CHECK(d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE));
            CHECK(d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE));
            CHECK(d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
            CHECK(d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_REVSUBTRACT));
            for(int i=1;i>=0;--i) {
                float face[]{i?0.f:1.f,0,i?-1.f:0.f,0};
                CHECK(d->SetPixelShaderConstantF(0,face,1));
                CHECK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,6,i*3,1));
            }
            CHECK(d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE));
        }
        CHECK(d->EndScene());
        CHECK(d->SetDepthStencilSurface(nullptr));
        CHECK(d->SetRenderTarget(0,back));
        CHECK(d->StretchRect(target,nullptr,single,nullptr,D3DTEXF_NONE));
        CHECK(d->GetRenderTargetData(single,read));
        D3DLOCKED_RECT r{};
        CHECK(read->LockRect(&r,nullptr,D3DLOCK_READONLY));
        auto* row=(BYTE*)r.pBits+32*r.Pitch;
        for(int j=0;j<3;++j) {
            int x=8+23*j;
            if(fp16) {
                auto* c=reinterpret_cast<const unsigned short*>(row)+4*x;
                DWORD value=0;
                for(int k:{3,0,1,2})
                    value=(value<<8)|DWORD(std::lround(255*DirectX::PackedVector::XMConvertHalfToFloat(c[k])));
                pixels[pass][j]=value;
            } else pixels[pass][j]=reinterpret_cast<const DWORD*>(row)[x];
        }
        CHECK(read->UnlockRect());
    }
    auto red=[](DWORD argb){return int((argb>>16)&255);};
    int f=pixels[2][1]>>24, farCoverage=red(pixels[3][1]);
    int g=(pixels[2][1]>>8)&255;
    int base=red(pixels[0][1]), reference=red(pixels[1][1]);
    float x=g/255.f*2-1, z=1-x;
    float decoded=z/std::sqrt(x*x+z*z);
    printf("%dx %s packed=%08lx/%08lx/%08lx farCoverage=%d incidence=%d decoded=%.3f base=%d reference=%d averaged=%.1f\n",
           count,fp16?"FP16":"RGBA8",pixels[2][0],pixels[2][1],pixels[2][2],farCoverage,f,decoded,base,reference,base*(1-.5*f/255));
    bool matched=true;
    for(int j=0;j<3;++j) matched &= std::abs(red(pixels[4][j])-red(pixels[1][j]))<=1;
    printf("native replay %d %s\n",red(pixels[4][1]),matched?"PASS":"FAIL");
    // Some drivers resolve UNORM RGB in gamma space even with sRGB writes off.
    // Treat this as a failed linear capture, independently of alpha coverage.
    return matched && (pixels[2][0]&0xffff0000)==0xffff0000 && (pixels[2][2]&0xffffff00)==0x00ffff00 &&
           red(pixels[3][0])==0 && red(pixels[3][2])==255 &&
           red(pixels[2][1])==255 && std::abs(f+farCoverage-255)<=1 &&
           std::abs(g-(255-f*.5))<=1 && std::abs(base-(102+.6*f))<=1 &&
           std::abs(reference-(102+26.*f/255))<=1 && (count==1 || (f>0 && f<255));
}

bool probe(IDirect3DDevice9* d, int count, int slots, bool mixed, bool alpha, const char* profile,bool receivers=false,bool fp16=false) {

    constexpr int W=64;
    auto ms=D3DMULTISAMPLE_TYPE(count==1?0:count);
    D3DFORMAT fmt[]{D3DFMT_X8R8G8B8,D3DFMT_R32F,D3DFMT_A8R8G8B8,D3DFMT_A8R8G8B8};
    if(!mixed) fmt[0]=fmt[1]=D3DFMT_A8R8G8B8;
    if(fp16) fmt[0]=D3DFMT_A16B16G16R16F;
    ComPtr<IDirect3DSurface9> targets[4],single[4],read[4],depth,back;
    CHECK(d->GetRenderTarget(0,&back));
    CHECK(d->CreateDepthStencilSurface(W,W,D3DFMT_D24S8,ms,0,FALSE,&depth,nullptr));
    for(int i=0;i<slots;++i) {
        CHECK(d->CreateRenderTarget(W,W,fmt[i],ms,0,FALSE,&targets[i],nullptr));
        CHECK(d->CreateRenderTarget(W,W,fmt[i],D3DMULTISAMPLE_NONE,0,FALSE,&single[i],nullptr));
        CHECK(d->CreateOffscreenPlainSurface(W,W,fmt[i],D3DPOOL_SYSTEMMEM,&read[i],nullptr));
    }
    const char ps[]=R"(
    float4 k:register(c0);
    void main(out float4 a:COLOR0,out float4 b:COLOR1,out float4 c:COLOR2,out float4 e:COLOR3){
        a=float4(1,0,0,k.a); b=12.5; c=float4(0,1,0,.25); e=float4(0,0,1,.75);
    })";
    ComPtr<ID3DBlob> code;
    CHECK(D3DCompile(ps,sizeof(ps)-1,nullptr,nullptr,nullptr,"main",profile,0,0,&code,nullptr));
    ComPtr<IDirect3DPixelShader9> shader;
    CHECK(d->CreatePixelShader((DWORD*)code->GetBufferPointer(),&shader));
    CHECK(d->SetPixelShader(shader.Get()));
    CHECK(d->SetFVF(D3DFVF_XYZRHW));
    CHECK(d->SetRenderState(D3DRS_MULTISAMPLEANTIALIAS,TRUE));
    CHECK(d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    CHECK(d->SetRenderState(D3DRS_ZENABLE,TRUE));
    CHECK(d->SetRenderState(D3DRS_ALPHATESTENABLE,alpha));
    CHECK(d->SetRenderState(D3DRS_ALPHAREF,128));
    CHECK(d->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATER));
    CHECK(d->SetRenderState(D3DRS_FOGTABLEMODE,D3DFOG_LINEAR));
    CHECK(d->SetRenderState(D3DRS_FOGSTART,0));
    CHECK(d->SetRenderState(D3DRS_FOGEND,std::bit_cast<DWORD>(1.f)));
    CHECK(d->SetRenderState(D3DRS_FOGCOLOR,0));
    float vertices[][4]{{0,0,.5,1},{150,0,.5,1},{0,150,.5,1},{63,0,.5,1},{0,63,.5,1},{0,0,.5,1}};
    if(receivers) for(int i=0;i<3;++i) vertices[i][2]=.75f;
    WORD indices[]{0,1,2,0,3,4};
    if(receivers) indices[3]=5;
    ComPtr<IDirect3DVertexBuffer9> vb;
    ComPtr<IDirect3DIndexBuffer9> ib;
    CHECK(d->CreateVertexBuffer(sizeof vertices,0,D3DFVF_XYZRHW,D3DPOOL_MANAGED,&vb,nullptr));
    CHECK(d->CreateIndexBuffer(sizeof indices,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr));
    void* data=nullptr;
    CHECK(vb->Lock(0,0,&data,0));
    std::memcpy(data,vertices,sizeof vertices);
    CHECK(vb->Unlock());
    CHECK(ib->Lock(0,0,&data,0));
    std::memcpy(data,indices,sizeof indices);
    CHECK(ib->Unlock());
    CHECK(d->SetStreamSource(0,vb.Get(),0,sizeof vertices[0]));
    CHECK(d->SetIndices(ib.Get()));
    if(receivers) return receiverProbe(d,count,targets[0].Get(),depth.Get(),single[0].Get(),read[0].Get(),back.Get(),fp16);
    bool valid=true;
    // Fixed-function fog applies to the stock ps_2_0 path only.
    for(int fog=0;fog<=(profile[3]=='2'?1:0);++fog) {
        // Initialize independently so failed MRT clears cannot return stale VRAM.
        for(int i=0;i<slots;++i) {
            CHECK(d->SetRenderTarget(0,targets[i].Get()));
            CHECK(d->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0));
        }
        for(int i=0;i<slots;++i) CHECK(d->SetRenderTarget(i,targets[i].Get()));
        CHECK(d->SetDepthStencilSurface(depth.Get()));
        CHECK(d->SetRenderState(D3DRS_FOGENABLE,fog));
        CHECK(d->Clear(0,nullptr,D3DCLEAR_ZBUFFER,0,1,0));
        CHECK(d->BeginScene());
        for(int accepted=alpha?0:1;accepted<=1;++accepted) {
            float k[]{0,0,0,float(accepted)};
            CHECK(d->SetPixelShaderConstantF(0,k,1));
            CHECK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,5,accepted*3,1));
        }
        CHECK(d->EndScene());
        CHECK(d->SetDepthStencilSurface(nullptr));
        for(int i=1;i<slots;++i) CHECK(d->SetRenderTarget(i,nullptr));
        CHECK(d->SetRenderTarget(0,back.Get()));
        DWORD pixels[5][3]{};
        for(int i=0;i<slots;++i) {
            CHECK(d->StretchRect(targets[i].Get(),nullptr,single[i].Get(),nullptr,D3DTEXF_NONE));
            CHECK(d->GetRenderTargetData(single[i].Get(),read[i].Get()));
            D3DLOCKED_RECT r{};
            CHECK(read[i]->LockRect(&r,nullptr,D3DLOCK_READONLY));
            for(int j=0;j<3;++j) pixels[i][j]=((DWORD*)((BYTE*)r.pBits+32*r.Pitch))[8+23*j];
            CHECK(read[i]->UnlockRect());
            DWORD expected[]{fog?0x7f0000u:0xff0000u,mixed?std::bit_cast<DWORD>(12.5f):0xffffffffu,0x4000ff00,0xbf0000ff};
            DWORD mask=i==0?0xffffff:0xffffffff;
            if((pixels[i][0]&mask)!=expected[i] || (pixels[i][2]&mask)!=0) valid=false;
            if(count>1) {
                float edge=i==1&&mixed?std::bit_cast<float>(pixels[i][1]):
                    float((pixels[i][1]>>(i==0?16:i==2?8:0))&255);
                float full=i==1&&mixed?12.5f:float(i==0&&fog?127:255);
                if(!(edge>0 && edge<full)) valid=false;
            }
            if(mixed) printf("  fog=%d RT%d inside=%08lx edge=%08lx outside=%08lx\n",
                fog,i,pixels[i][0],pixels[i][1],pixels[i][2]);
        }
    }
    return valid;
}
int main(int argc,char** argv){
    ComPtr<IDirect3D9> api;
    auto dll=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll) return 1;
    auto create=reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(dll,"Direct3DCreate9"));
    if(!create) return 1;
    api.Attach(create(D3D_SDK_VERSION));
    D3DPRESENT_PARAMETERS p{};
    p.hDeviceWindow=CreateWindowW(L"STATIC",nullptr,WS_OVERLAPPEDWINDOW,0,0,64,64,nullptr,nullptr,nullptr,nullptr);
    p.Windowed=TRUE;p.SwapEffect=D3DSWAPEFFECT_DISCARD;
    p.BackBufferWidth=p.BackBufferHeight=64;
    ComPtr<IDirect3DDevice9> d;
    if(!api||FAILED(api->CreateDevice(0,D3DDEVTYPE_HAL,p.hDeviceWindow,D3DCREATE_HARDWARE_VERTEXPROCESSING,&p,&d)))return 1;
    D3DADAPTER_IDENTIFIER9 id{};
    api->GetAdapterIdentifier(0,0,&id);
    printf("%s\n",id.Description);
    bool ok=true;
    if(argc==2 && !std::strcmp(argv[1],"--receivers")) {
        for(bool fp16:{false,true}) for(int n:{1,2,4}) {
            bool linear=probe(d.Get(),n,1,false,false,"ps_3_0",true,fp16);
            printf("linear capture %s\n",linear?"PASS":"FAIL");
            if (!linear) ok=false;
        }
        return ok?0:1;
    }
    for(auto profile:{"ps_2_0","ps_3_0"}) for(int n:{1,2,4}) {
        for(int i=1;i<=5;++i) {
            bool mixed=i==5;
            int slots=mixed?4:i;
            bool pass=probe(d.Get(),n,slots,mixed,mixed,profile);
            printf("%s %dx %d RT %s %s\n",profile,n,slots,mixed?"scene + alpha test":"RGBA8",pass?"PASS":"FAIL");
            if(!pass) ok=false;
        }
    }
    return ok?0:1;
}
