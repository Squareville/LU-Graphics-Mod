#include "fixture.h"
#include "passes.h"

namespace fixture {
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
} // namespace fixture
