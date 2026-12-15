#pragma once
#include "gtao.h"
#include <cstdio>
#include <unordered_map>

namespace lu {
class DrawTrace {
    FILE* file=nullptr;
    ULONGLONG start=0, next=0, elapsed=0;
    unsigned frame=0, rows=0;
    std::unordered_map<const void*,unsigned> ids;
    unsigned id(const void* p) {
        if (!p) return 0;
        return ids.try_emplace(p,static_cast<unsigned>(ids.size()+1)).first->second;
    }
public:
    bool sampling=false;
    ~DrawTrace() { stop(); }
    void stop() {
        if (file) fclose(file);
        file=nullptr;
        sampling=false;
        ids.clear();
    }
    void begin(const wchar_t* dir) {
        stop();
        wchar_t path[MAX_PATH]{};
        start=GetTickCount64();
        if (swprintf_s(path,L"%sLU-draws-%lu-%llu.csv",dir,GetCurrentProcessId(),start)<0 ||
            _wfopen_s(&file,path,L"wbx")) return;
        fputs("frame,ms,draw,scene,kind,type,base,min,vertices,start,primitives,vb,ib,offset,stride,vbUsage,ibUsage,"
              "texture0,texture1,depth,write,zfunc,alphaTest,alphaFunc,alphaRef,blend,src,dst,cull,ps,vs,category,x,y,z\n",file);
        frame=rows=0;
        elapsed=0;
        next=start+125;
        sampling=true;
    }
    void present() {
        if (!file) return;
        if (sampling) {
            if (fflush(file) || ++frame>=32) { stop(); return; }
            sampling=false;
        }
        auto now=GetTickCount64();
        if (now-start>=4000) { stop(); return; }
        if (now>=next) {
            elapsed=now-start;
            next=now+125;
            rows=0;
            sampling=true;
        }
    }
    void record(IDirect3DDevice9* d,bool scene,const char* kind,D3DPRIMITIVETYPE type,
                INT base,UINT min,UINT vertices,UINT first,UINT count,UINT stride,
                std::string_view ps,std::string_view vs) {
        if (rows>=4096) return;
        auto api=d->lpVtbl;
        UINT offset=0;
        IDirect3DVertexBuffer9* v=nullptr;
        IDirect3DIndexBuffer9* i=nullptr;
        if (!stride) {
            api->GetStreamSource(d,0,&v,&offset,&stride);
            if (kind[0]=='I') api->GetIndices(d,&i);
        }
        Com<IDirect3DVertexBuffer9> vb(v);
        Com<IDirect3DIndexBuffer9> ib(i);
        D3DVERTEXBUFFER_DESC vd{};
        D3DINDEXBUFFER_DESC ix{};
        if (v) v->lpVtbl->GetDesc(v,&vd);
        if (i) i->lpVtbl->GetDesc(i,&ix);
        fprintf(file,"%u,%llu,%u,%d,%s,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,%lu,%lu",
                frame,elapsed,rows++,int(scene),kind,UINT(type),base,min,vertices,first,count,
                id(v),id(i),offset,stride,vd.Usage,ix.Usage);
        for (DWORD slot : {0u,1u}) {
            IDirect3DBaseTexture9* t=nullptr;
            api->GetTexture(d,slot,&t);
            Com<IDirect3DBaseTexture9> texture(t);
            fprintf(file,",%u",id(t));
        }
        for (auto key : {D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ZFUNC,D3DRS_ALPHATESTENABLE,
                         D3DRS_ALPHAFUNC,D3DRS_ALPHAREF,D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,
                         D3DRS_DESTBLEND,D3DRS_CULLMODE}) {
            DWORD value=0;
            if (SUCCEEDED(api->GetRenderState(d,key,&value))) fprintf(file,",%lu",value);
            else fputc(',',file);
        }
        auto m=lookupMaterial(ps,vs);
        auto category=!m ? "unknown" : m->caster==Caster::skinned ? "skinned" :
                      m->caster==Caster::item ? "item" : "other";
        fprintf(file,",%s,%s,%s",ps.empty()?"":ps.data(),vs.empty()?"":vs.data(),category);
        float xyz[3]{};
        if (m && modelOrigin(d,m->clip,xyz)) fprintf(file,",%.6g,%.6g,%.6g\n",xyz[0],xyz[1],xyz[2]);
        else fputs(",,,\n",file);
    }
};
}
