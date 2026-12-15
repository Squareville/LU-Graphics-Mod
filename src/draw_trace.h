#pragma once
#include "gtao.h"
#include "trace_vertices.h"
#include "../tools/lot_probe/bindings.h"
#include <cstdio>
#include <unordered_map>

namespace lu {
class DrawTrace {
    VertexTrace buffers;
    FILE* file=nullptr;
    FILE* refs=nullptr;
    lot::Visit visit=nullptr;
    ULONGLONG start=0, next=0, elapsed=0;
    unsigned frame=0, rows=0;
    std::unordered_map<const void*,unsigned> ids;
    unsigned id(const void* p) {
        if (!p) return 0;
        return ids.try_emplace(p,static_cast<unsigned>(ids.size()+1)).first->second;
    }
    unsigned known(const void* p) const {
        auto it=ids.find(p);
        return it==ids.end() ? 0u : it->second;
    }
    static void __cdecl report(void* context,const lot::Binding& item) {
        auto& t=*static_cast<DrawTrace*>(context);
        const auto vb=t.known(item.vb),ib=t.known(item.ib);
        if (!vb && !ib) return;
        fprintf(t.refs,"%u,%llu,%d,%u,%u,%u,%u,%016llx\n",t.frame,item.object,
                item.lot,item.vertices,vb,ib,item.stride,item.hash);
    }
public:
    bool sampling=false;
    ~DrawTrace() { stop(); }
    void stop() {
        buffers.stop();
        if (refs) fclose(refs);
        refs=nullptr;
        visit=nullptr;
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
        buffers.begin(dir,start);
        if (auto mod=GetModuleHandleW(L"LotProbe.dll")) {
            auto fn=GetProcAddress(mod,"VisitLotBuffers");
            if (fn && swprintf_s(path,L"%sLU-refs-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
                !_wfopen_s(&refs,path,L"wbx")) {
                static_assert(sizeof(fn)==sizeof(visit));
                std::memcpy(&visit,&fn,sizeof(fn));
                fputs("frame,object,lot,vertices,vb,ib,stride,xyzHash\n",refs);
            }
        }
        frame=rows=0;
        elapsed=0;
        next=start+125;
        sampling=true;
    }
    void present(IDirect3DDevice9* d) {
        if (!file) return;
        if (sampling) {
            if (visit) {
                lot::Stats stats{};
                int status=visit(this,report,&stats);
                fprintf(refs,"# frame=%u status=%d live=%u roots=%u meshes=%u data=%u streams=%u faults=%u\n",
                        frame,status,stats.objects,stats.roots,stats.meshes,stats.data,stats.streams,stats.faults);
                if (fflush(refs) || status || stats.faults) visit=nullptr;
            }
            buffers.flush(d);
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
        if (m && v && i && !base && !min && !first && !offset && !(vd.Usage&D3DUSAGE_DYNAMIC))
            buffers.add(d,v,id(v),id(i),vertices,stride);
        auto category=!m ? "unknown" : m->caster==Caster::skinned ? "skinned" :
                      m->caster==Caster::item ? "item" : "other";
        fprintf(file,",%s,%s,%s",ps.empty()?"":ps.data(),vs.empty()?"":vs.data(),category);
        float xyz[3]{};
        if (m && modelOrigin(d,m->clip,xyz)) fprintf(file,",%.6g,%.6g,%.6g\n",xyz[0],xyz[1],xyz[2]);
        else fputs(",,,\n",file);
    }
};
}
