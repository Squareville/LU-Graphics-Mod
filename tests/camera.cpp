#include "fixture.h"
#include "fullscreen.h"

namespace fixture {
static_assert(std::string_view(lu::fullscreenEffect("896ef1389a56e7192fdf85b903240a09021e6e252a6968e28fc708a1875a106a"))=="Blur");
static_assert(std::string_view(lu::fullscreenEffect("unrecognized")).empty());

static unsigned cameraFrame(IDirect3DDevice9* d,const wchar_t* mode,int scale) {
    const bool combined=!wcscmp(mode,L"camera-combined");
    const bool fringe=combined || !wcscmp(mode,L"camera-fringe");
    const bool grain=combined || !wcscmp(mode,L"camera-grain");
    const bool vignette=combined || !wcscmp(mode,L"camera");
    const float w=640.f*scale,h=360.f*scale;
    auto a=d->lpVtbl;
    IDirect3DSurface9* back=nullptr;
    check(a->GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back),"camera backbuffer");
    Com<IDirect3DSurface9> screen(back);
    check(a->BeginScene(d),"camera begin");
    check(a->Clear(d,0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0,1,0),"camera clear");
    check(a->SetFVF(d,D3DFVF_XYZRHW|D3DFVF_DIFFUSE),"camera layout");
    check(a->SetRenderState(d,D3DRS_LIGHTING,FALSE),"camera lighting");
    check(a->SetRenderState(d,D3DRS_CULLMODE,D3DCULL_NONE),"camera cull");
    auto quad=[&](float x,float y,float r,float b,DWORD color) {
        const struct { float x,y,z,w; DWORD rgb; } q[]={
            {x,y,.5f,1,color},{r,y,.5f,1,color},{x,b,.5f,1,color},{r,b,.5f,1,color}};
        check(a->DrawPrimitiveUP(d,D3DPT_TRIANGLESTRIP,2,q,sizeof q[0]),"camera quad");
    };
    check(a->SetRenderState(d,D3DRS_ZENABLE,FALSE),"background depth");
    quad(0,0,w,h,0xff000000);
    check(a->SetRenderState(d,D3DRS_ZENABLE,TRUE),"world depth");
    quad(-.5f,-.5f,w-.5f,h-.5f,0xff808080);
    quad(w-40,0,w,40,0xff80ffff);
    // Sharp steps at the center and near the right edge.
    for (float left : {w/2,7*w/8}) {
        quad(left-20.5f,h/2-20,left-.5f,h/2+20,0xff000000);
        quad(left-.5f,h/2-20,left+19.5f,h/2+20,0xffffffff);
    }
    check(a->SetRenderState(d,D3DRS_ZENABLE,FALSE),"UI depth");
    quad(0,0,40,40,0xff406080);
    DWORD state=0;
    check(a->GetRenderState(d,D3DRS_ZENABLE,&state),"read UI state");
    require(!state,"UI depth changed");
    check(a->EndScene(d),"camera end");
    IDirect3DSurface9* copy=nullptr;
    check(a->CreateOffscreenPlainSurface(d,640*scale,360*scale,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr),"camera copy");
    Com<IDirect3DSurface9> hold(copy);
    check(a->GetRenderTargetData(d,back,copy),"camera readback");
    D3DLOCKED_RECT lock{};
    check(copy->lpVtbl->LockRect(copy,&lock,nullptr,D3DLOCK_READONLY),"camera lock");
    auto pixel=[&](int x,int y) {
        return reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch)[x]&0xffffff;
    };
    const int mid=180*scale,right=560*scale;
    require(!pixel(320*scale-1,mid) && pixel(320*scale,mid)==0xffffff,"center step changed");
    auto dark=pixel(right-1,mid),light=pixel(right,mid);
    if (fringe) {
        int shift=int(dark>>16)-int((dark>>8)&255);
        require(abs(shift-27*scale)<=3 && (light&255)<255,"channel shift or resolution scaling");
    } else require(!dark && light==0xffffff,"unrequested fringe");
    const int corner=int(pixel(5,360*scale-5)&255);
    require(abs(corner-(vignette ? 96 : 128))<=(grain ? 6 : 0),"corner strength");
    if (vignette && !grain) {
        auto edge=pixel(320*scale,360*scale-5);
        require(edge>0x606060 && edge<0x808080,"soft edge");
        require(pixel(640*scale-10,10)==0x80ffff,"highlight changed");
    }
    unsigned hash=0;
    int bias=0,energy=0,adjacent=0;
    for (int y=60;y<124;++y) {
        for (int x=220;x<284;++x) {
            auto rgb=pixel(x*scale,y+mid-100);
            int value=int(rgb&255);
            require(rgb==DWORD(value)*0x010101,"colored noise");
            int noise=value-128;
            bias+=noise;
            energy+=noise*noise;
            if (scale==2) adjacent+=noise*(int(pixel(x*scale+1,y+mid-100)&255)-128);
            hash=hash*31+value;
        }
    }
    // At the default 8% strength, mid-gray grain is about one 8-bit step RMS.
    require(abs(bias)<1024 && (grain ? energy>2000 && energy<6000 : !energy),"grain strength or bias");
    if (grain && scale==2) require(combined ? adjacent>energy/5 : adjacent<energy/5,"grain size");
    require(pixel(10,10)==0x406080,"UI changed");
    check(copy->lpVtbl->UnlockRect(copy),"camera unlock");
    return hash;
}

void cameraTest(IDirect3DDevice9* d,const wchar_t* mode,int scale) {
    unsigned first=cameraFrame(d,mode,scale);
    check(d->lpVtbl->Present(d,nullptr,nullptr,nullptr,nullptr),"camera present");
    unsigned second=cameraFrame(d,mode,scale);
    bool animated=!wcscmp(mode,L"camera-grain") || !wcscmp(mode,L"camera-combined");
    require((first!=second)==animated,"unexpected grain animation");
}
} // namespace fixture
