#include "fixture.h"
#include "fullscreen.h"

namespace fixture {
static_assert(std::string_view(lu::fullscreenEffect("896ef1389a56e7192fdf85b903240a09021e6e252a6968e28fc708a1875a106a"))=="Blur");
static_assert(std::string_view(lu::fullscreenEffect("unrecognized")).empty());

void cameraTest(IDirect3DDevice9* d) {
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
    quad(0,0,640,360,0xff000000);
    check(a->SetRenderState(d,D3DRS_ZENABLE,TRUE),"world depth");
    quad(-.5f,-.5f,639.5f,359.5f,0xff808080);
    quad(600,0,640,40,0xff80ffff);
    check(a->SetRenderState(d,D3DRS_ZENABLE,FALSE),"UI depth");
    quad(0,0,40,40,0xff406080);
    DWORD state=0;
    check(a->GetRenderState(d,D3DRS_ZENABLE,&state),"read UI state");
    require(!state,"UI depth changed");
    check(a->EndScene(d),"camera end");
    IDirect3DSurface9* copy=nullptr;
    check(a->CreateOffscreenPlainSurface(d,640,360,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr),"camera copy");
    Com<IDirect3DSurface9> hold(copy);
    check(a->GetRenderTargetData(d,back,copy),"camera readback");
    D3DLOCKED_RECT lock{};
    check(copy->lpVtbl->LockRect(copy,&lock,nullptr,D3DLOCK_READONLY),"camera lock");
    auto pixel=[&](int x,int y) {
        return reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch)[x]&0xffffff;
    };
    require(pixel(320,180)==0x808080,"center changed");
    require(pixel(5,355)==0x606060 && pixel(634,355)==0x606060,"corner strength");
    require(pixel(320,355)>0x606060 && pixel(320,355)<0x808080,"soft edge");
    require(pixel(630,10)==0x80ffff,"highlight changed");
    require(pixel(10,10)==0x406080,"UI changed");
    check(copy->lpVtbl->UnlockRect(copy),"camera unlock");
}
} // namespace fixture
