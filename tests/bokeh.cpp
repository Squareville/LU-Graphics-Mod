#include "fixture.h"
#include <vector>

namespace fixture {
// Use the actual FullscreenEffects pair from the hash-checked local client.
void bokehTest(IDirect3DDevice9* d,const wchar_t* path,int percent) {
    FILE* file=nullptr;
    require(!_wfopen_s(&file,path,L"rb"),"open fullscreen effects");
    std::vector<DWORD> code(4096);
    require(fread(code.data(),4,code.size(),file)>=13056/4,"read fullscreen effects");
    fclose(file);
    auto a=d->lpVtbl;
    IDirect3DPixelShader9* ps=nullptr;
    IDirect3DVertexShader9* vs=nullptr;
    check(a->CreatePixelShader(d,code.data()+10892/4,&ps),"stock blur");
    check(a->CreateVertexShader(d,code.data()+12476/4,&vs),"stock fullscreen VS");
    Com<IDirect3DPixelShader9> pixel(ps);
    Com<IDirect3DVertexShader9> vertex(vs);
    IDirect3DSurface9 *back=nullptr,*rt=nullptr,*copy=nullptr;
    IDirect3DTexture9* tex=nullptr;
    check(a->GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back),"backbuffer");
    Com<IDirect3DSurface9> screen(back);
    check(a->CreateTexture(d,640,360,1,D3DUSAGE_RENDERTARGET,D3DFMT_X8R8G8B8,D3DPOOL_DEFAULT,&tex,nullptr),"scene texture");
    Com<IDirect3DTexture9> source(tex);
    check(tex->lpVtbl->GetSurfaceLevel(tex,0,&rt),"scene surface");
    Com<IDirect3DSurface9> surface(rt);
    check(a->CreateOffscreenPlainSurface(d,640,360,D3DFMT_X8R8G8B8,D3DPOOL_SYSTEMMEM,&copy,nullptr),"readback");
    Com<IDirect3DSurface9> readback(copy);

    IDirect3DVertexBuffer9* vb=nullptr;
    IDirect3DIndexBuffer9* ib=nullptr;
    const float x=1.f/640,y=1.f/360;
    const float quad[][5]={{-1-x,1+y,0,0,0},{1-x,1+y,0,1,0},{-1-x,-1+y,0,0,1},{1-x,-1+y,0,1,1}};
    const WORD indices[]={0,1,2,2,1,3};
    const DWORD layout=D3DFVF_XYZ|D3DFVF_TEX1;
    check(a->CreateVertexBuffer(d,sizeof quad,0,layout,D3DPOOL_MANAGED,&vb,nullptr),"VB");
    check(a->CreateIndexBuffer(d,sizeof indices,0,D3DFMT_INDEX16,D3DPOOL_MANAGED,&ib,nullptr),"IB");
    Com<IDirect3DVertexBuffer9> vertices(vb);
    Com<IDirect3DIndexBuffer9> elements(ib);
    void* data=nullptr;
    check(vb->lpVtbl->Lock(vb,0,0,&data,0),"VB lock");
    memcpy(data,quad,sizeof quad);
    check(vb->lpVtbl->Unlock(vb),"VB unlock");
    check(ib->lpVtbl->Lock(ib,0,0,&data,0),"IB lock");
    memcpy(data,indices,sizeof indices);
    check(ib->lpVtbl->Unlock(ib),"IB unlock");
    check(a->SetStreamSource(d,0,vb,0,sizeof quad[0]),"stream");
    check(a->SetIndices(d,ib),"indices");
    check(a->SetFVF(d,layout),"layout");
    check(a->SetVertexShader(d,vs),"VS");
    check(a->SetPixelShader(d,ps),"PS");
    const float identity[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    check(a->SetVertexShaderConstantF(d,0,identity,4),"transform");
    check(a->SetRenderState(d,D3DRS_CULLMODE,D3DCULL_NONE),"cull");
    check(a->SetRenderState(d,D3DRS_ZENABLE,FALSE),"depth");
    for (int reach:{0,8,16}) {
        check(a->BeginScene(d),"begin");
        check(a->SetTexture(d,0,nullptr),"detach");
        check(a->SetRenderTarget(d,0,rt),"world");
        check(a->Clear(d,0,nullptr,7,0,1,0),"clear world");
        D3DRECT quadrant{320,180,640,360};
        check(a->Clear(d,1,&quadrant,D3DCLEAR_TARGET,0xffffffff,1,0),"bright quadrant");
        check(a->SetRenderTarget(d,0,back),"composite");
        check(a->Clear(d,0,nullptr,7,0,1,0),"clear screen");
        check(a->SetTexture(d,0,reinterpret_cast<IDirect3DBaseTexture9*>(tex)),"scene");
        float constants[17][4]{};
        for (int i=0;i<8;++i) {
            constants[i][0]=.125f;
            constants[i+8][0]=(i%2 ? 1.f : -1.f)*reach/640;
        }
        constants[16][0]=42;
        check(a->SetPixelShaderConstantF(d,0,constants[0],17),"animation");
        check(a->DrawIndexedPrimitive(d,D3DPT_TRIANGLELIST,0,0,4,0,2),"blur");
        IDirect3DPixelShader9* bound=nullptr;
        check(a->GetPixelShader(d,&bound),"restore PS");
        Com<IDirect3DPixelShader9> hold(bound);
        DWORD filter=0;
        float restored[4]{};
        check(a->GetSamplerState(d,0,D3DSAMP_MAGFILTER,&filter),"restore sampler");
        check(a->GetPixelShaderConstantF(d,16,restored,1),"restore constants");
        require(bound==ps && filter==D3DTEXF_POINT && restored[0]==42,"blur leaked state");
        check(a->EndScene(d),"end");
        check(a->GetRenderTargetData(d,back,copy),"read pixels");
        D3DLOCKED_RECT lock{};
        check(copy->lpVtbl->LockRect(copy,&lock,nullptr,D3DLOCK_READONLY),"lock");
        auto sample=[&](int px,int py) {
            return reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(lock.pBits)+py*lock.Pitch)[px]&255;
        };
        require(sample(450,250)==255 && !sample(100,100),"flat colors changed");
        if (percent && reach) {
            int radius=reach*percent/100;
            require(sample(320-radius/2,250)>40 && sample(450,180-radius/2)>40,"missing circular blur");
            require(!sample(319-radius,250) && !sample(450,179-radius),"radius exceeded");
            require(sample(319,250)>135,"highlight lost");
        } else {
            const auto edge=sample(319,250);
            std::printf("native reach %d: edge %lu, outside %lu\n",reach,edge,sample(450,179));
            require(!sample(450,179) && (reach ? (edge==127 || edge==128) : edge==0),"native blur changed");
        }
        check(copy->lpVtbl->UnlockRect(copy),"unlock");
        check(a->Present(d,nullptr,nullptr,nullptr,nullptr),"present");
    }
}
} // namespace fixture
