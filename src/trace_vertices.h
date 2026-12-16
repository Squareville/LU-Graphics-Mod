#pragma once
#include "msaa.h"
#include "../tools/LUGraphics/fingerprint.h"
#include "TraceVS.h"
#include "TracePS.h"
#include <cstdio>
#include <algorithm>
#include <set>
#include <tuple>
#include <vector>

namespace lu {
// Capture only static, zero-based, float3 POSITION0 draws. The source may be
// WRITEONLY. Sample it as a GPU input without ever locking the vertex buffer.
class VertexTrace {
    struct Sample {
        Com<IDirect3DVertexBuffer9> source;
        UINT vb,ib,count,stride;
    };
    std::vector<Sample> pending;
    std::set<std::tuple<UINT,UINT,UINT,UINT>> seen;
    FILE* file=nullptr;
public:
    explicit VertexTrace(FILE* sink=nullptr):file(sink) {}
    ~VertexTrace() { stop(); }
    void stop() {
        pending.clear();
        seen.clear();
        if (file) fclose(file);
        file=nullptr;
    }
    void begin(const wchar_t* dir,ULONGLONG start) {
        stop();
        if (!GetModuleHandleW(L"LUGraphics.dll")) return;
        wchar_t path[MAX_PATH];
        if (swprintf_s(path,L"%sLU-buffers-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0)
            _wfopen_s(&file,path,L"wbx");
        if (file) fputs("vb,ib,vertices,stride,xyzHash\n",file);
    }
    void add(IDirect3DDevice9* d,IDirect3DVertexBuffer9* v,UINT vb,UINT ib,UINT count,UINT stride) {
        if (!file || !count || stride<12 || !seen.emplace(vb,ib,count,stride).second) return;
        IDirect3DVertexDeclaration9* raw=nullptr;
        if (FAILED(d->lpVtbl->GetVertexDeclaration(d,&raw)) || !raw) return;
        Com<IDirect3DVertexDeclaration9> decl(raw);
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1];
        UINT n=MAXD3DDECLLENGTH+1;
        if (FAILED(raw->lpVtbl->GetDeclaration(raw,elements,&n))) return;
        const auto& e=elements[0];
        if (!n || e.Stream || e.Offset || e.Usage!=D3DDECLUSAGE_POSITION || e.UsageIndex ||
            e.Type!=D3DDECLTYPE_FLOAT3) return;
        v->lpVtbl->AddRef(v);
        pending.push_back({Com<IDirect3DVertexBuffer9>(v),vb,ib,count,stride});
    }
    void flush(IDirect3DDevice9* d) {
        if (pending.empty()) return;
        std::vector<Sample> batch;
        batch.swap(pending);
        constexpr UINT width=lot::samples;
        const UINT height=static_cast<UINT>(batch.size());
        auto a=d->lpVtbl;
        IDirect3DVertexShader9* vs=nullptr;
        IDirect3DPixelShader9* ps=nullptr;
        IDirect3DVertexDeclaration9* decl=nullptr;
        IDirect3DSurface9 *rt=nullptr,*read=nullptr,*old=nullptr,*depth=nullptr;
        IDirect3DVertexBuffer9* columns=nullptr;
        IDirect3DStateBlock9* state=nullptr;
        const D3DVERTEXELEMENT9 layout[]{
            {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
            {1,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
        if (FAILED(a->CreateVertexShader(d,reinterpret_cast<const DWORD*>(TraceVS),&vs))) return;
        Com<IDirect3DVertexShader9> v(vs);
        if (FAILED(a->CreatePixelShader(d,reinterpret_cast<const DWORD*>(TracePS),&ps))) return;
        Com<IDirect3DPixelShader9> p(ps);
        if (FAILED(a->CreateVertexDeclaration(d,layout,&decl))) return;
        Com<IDirect3DVertexDeclaration9> layoutRef(decl);
        constexpr auto fmt=D3DFMT_A32B32G32R32F;
        if (FAILED(a->CreateRenderTarget(d,width,height,fmt,D3DMULTISAMPLE_NONE,0,FALSE,&rt,nullptr))) return;
        Com<IDirect3DSurface9> target(rt);
        if (FAILED(a->CreateOffscreenPlainSurface(d,width,height,fmt,D3DPOOL_SYSTEMMEM,&read,nullptr))) return;
        Com<IDirect3DSurface9> system(read);
        if (FAILED(a->CreateVertexBuffer(d,width*4,0,0,D3DPOOL_DEFAULT,&columns,nullptr))) return;
        Com<IDirect3DVertexBuffer9> col(columns);
        void* data=nullptr;
        if (FAILED(columns->lpVtbl->Lock(columns,0,0,&data,0))) return;
        for (UINT i=0;i<width;++i) static_cast<float*>(data)[i]=2.f*i/width-1.f;
        if (FAILED(columns->lpVtbl->Unlock(columns))) return;
        if (FAILED(a->GetRenderTarget(d,0,&old))) return;
        Com<IDirect3DSurface9> original(old);
        auto hr=a->GetDepthStencilSurface(d,&depth);
        if (FAILED(hr) && hr!=D3DERR_NOTFOUND) return;
        Com<IDirect3DSurface9> originalDepth(depth);
        IDirect3DSurface9* extra=nullptr;
        if (SUCCEEDED(a->GetRenderTarget(d,1,&extra)) && extra) {extra->lpVtbl->Release(extra);return;}
        D3DVIEWPORT9 viewport{};
        if (FAILED(a->GetViewport(d,&viewport))) return;
        if (FAILED(a->CreateStateBlock(d,D3DSBT_ALL,&state))) return;
        Com<IDirect3DStateBlock9> saved(state);
        if (FAILED(a->BeginScene(d))) return;
        auto draw=[&]() {
            if (FAILED(a->SetDepthStencilSurface(d,nullptr)) || FAILED(a->SetRenderTarget(d,0,rt)) ||
                FAILED(a->SetVertexShader(d,vs)) || FAILED(a->SetPixelShader(d,ps)) ||
                FAILED(a->SetVertexDeclaration(d,decl)) || FAILED(a->SetStreamSource(d,1,columns,0,4)) ||
                FAILED(a->SetStreamSourceFreq(d,0,1)) || FAILED(a->SetStreamSourceFreq(d,1,1))) return false;
            for (auto key:{D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_STENCILENABLE,D3DRS_SCISSORTESTENABLE,
                          D3DRS_ALPHABLENDENABLE,D3DRS_ALPHATESTENABLE,D3DRS_CLIPPLANEENABLE,
                          D3DRS_FOGENABLE,D3DRS_POINTSCALEENABLE,D3DRS_POINTSPRITEENABLE,D3DRS_SRGBWRITEENABLE})
                if (FAILED(a->SetRenderState(d,key,0))) return false;
            if (FAILED(a->SetRenderState(d,D3DRS_POINTSIZE,0x3f800000)) ||
                FAILED(a->SetRenderState(d,D3DRS_POINTSIZE_MIN,0x3f800000)) ||
                FAILED(a->SetRenderState(d,D3DRS_POINTSIZE_MAX,0x3f800000)) ||
                FAILED(a->SetRenderState(d,D3DRS_COLORWRITEENABLE,15)) ||
                FAILED(a->Clear(d,0,nullptr,D3DCLEAR_TARGET,0,1,0))) return false;
            for (UINT y=0;y<height;++y) {
                auto& s=batch[y];
                float row[]{1.f-2.f*y/height,0,0,0};
                if (FAILED(a->SetVertexShaderConstantF(d,0,row,1)) ||
                    FAILED(a->SetStreamSource(d,0,s.source.get(),0,s.stride)) ||
                    FAILED(a->DrawPrimitive(d,D3DPT_POINTLIST,0,(std::min)(s.count,width)))) return false;
            }
            return true;
        };
        bool ok=draw();
        a->EndScene(d);
        a->SetRenderTarget(d,0,old);
        a->SetDepthStencilSurface(d,depth);
        state->lpVtbl->Apply(state);
        a->SetViewport(d,&viewport);
        if (!ok || FAILED(a->GetRenderTargetData(d,rt,read))) return;
        D3DLOCKED_RECT lock{};
        if (FAILED(read->lpVtbl->LockRect(read,&lock,nullptr,D3DLOCK_READONLY))) return;
        for (UINT y=0;y<height;++y) {
            auto& s=batch[y];
            auto ptr=reinterpret_cast<const float*>(static_cast<const BYTE*>(lock.pBits)+y*lock.Pitch);
            bool written=true;
            for (UINT x=0;x<(std::min)(s.count,width);++x) written &= ptr[x*4+3]==1.f;
            if (written) fprintf(file,"%u,%u,%u,%u,%016llx\n",s.vb,s.ib,s.count,s.stride,
                                 lot::fingerprint(ptr,s.count,16));
        }
        read->lpVtbl->UnlockRect(read);
        fflush(file);
    }
};
}
