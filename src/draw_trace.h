#pragma once
#include "lighting.h"
#include "fullscreen.h"
#include "trace_vertices.h"
#include "../shared/bindings.h"
#include <bit>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace lu {
class DrawTrace {
    VertexTrace buffers;
    FILE* file=nullptr;
    FILE* refs=nullptr;
    FILE* targets=nullptr;
    FILE* shadows=nullptr;
    unsigned events=0;
    bool needSnapshot=true;
    lot::Visit visit=nullptr;
    ULONGLONG start=0, next=0, elapsed=0;
    unsigned frame=0, rows=0;
    std::unordered_map<const void*,unsigned> ids;
    std::unordered_set<unsigned> tracedGloss;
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
        if (shadows) fclose(shadows);
        shadows=nullptr;
        if (targets) fclose(targets);
        targets=nullptr;
        if (refs) fclose(refs);
        refs=nullptr;
        visit=nullptr;
        if (file) fclose(file);
        file=nullptr;
        sampling=false;
        ids.clear();
        tracedGloss.clear();
    }
    void begin(const wchar_t* dir) {
        stop();
        wchar_t path[MAX_PATH]{};
        start=GetTickCount64();
        if (swprintf_s(path,L"%sLU-draws-%lu-%llu.csv",dir,GetCurrentProcessId(),start)<0 ||
            _wfopen_s(&file,path,L"wbx")) return;
        fputs("frame,ms,draw,scene,kind,type,base,min,vertices,start,primitives,vb,ib,offset,stride,vbUsage,ibUsage,"
              "texture0,texture1,depth,write,zfunc,alphaTest,alphaFunc,alphaRef,blend,src,dst,cull,ps,vs,category,x,y,z,stockMinifigGloss,glossInfo,"
              "reflective,materialScale,fogEnabled,fogTable,fogVertex,fogStart,fogEnd,fogDensity,ssrWeight,fullscreen,texture2,volumeMask,sourceWidth,sourceHeight\n",file);
        if (swprintf_s(path,L"%sLU-targets-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
            !_wfopen_s(&targets,path,L"wbx"))
            fputs("frame,ms,draw,event,slot,surface,texture,width,height,format,samples,backbuffer,"
                  "depthSurface,depthWidth,depthHeight,depthFormat,depthSamples,vx,vy,vw,vh,flags,rects,z,stencil\n",targets);
        if (swprintf_s(path,L"%sLU-shadows-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
            !_wfopen_s(&shadows,path,L"wbx"))
            fputs("frame,ms,draw,mode,enabled,draws,receivers,selected,characters,lightInputs,found,sunX,sunY,sunZ,shadowHR,replayHR,ready\n",shadows);
        buffers.begin(dir,start);
        if (auto mod=GetModuleHandleW(L"lugraphics.dll")) {
            auto fn=GetProcAddress(mod,"VisitLotBuffers");
            if (fn && swprintf_s(path,L"%sLU-refs-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
                !_wfopen_s(&refs,path,L"wbx")) {
                static_assert(sizeof(fn)==sizeof(visit));
                std::memcpy(&visit,&fn,sizeof(fn));
                fputs("frame,object,lot,vertices,vb,ib,stride,xyzHash\n",refs);
            }
        }
        frame=rows=events=0;
        needSnapshot=true;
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
            if (targets && fflush(targets)) { fclose(targets); targets=nullptr; }
            if (shadows && fflush(shadows)) { fclose(shadows); shadows=nullptr; }
            buffers.flush(d);
            if (fflush(file) || ++frame>=32) { stop(); return; }
            sampling=false;
        }
        auto now=GetTickCount64();
        if (now-start>=4000) { stop(); return; }
        if (now>=next) {
            elapsed=now-start;
            next=now+125;
            rows=events=0;
            needSnapshot=true;
            sampling=true;
        }
    }
    void shadowPass(const Lighting& lighting,RenderView mode,HRESULT replay) {
        if (!shadows || !sampling) return;
        unsigned selected=0,characters=0,inputs=0;
        for (const auto& state:lighting.geometry.states) {
            selected+=state.selected;
            characters+=state.selected && state.group==Group::characters;
            inputs+=!state.cutout && state.material->light>=0;
        }
        const auto& r=lighting.shadow.report;
        fprintf(shadows,"%u,%llu,%u,%u,%d,%zu,%d,%u,%u,%u,%d,%.8g,%.8g,%.8g,%08lx,%08lx,%d\n",
            frame,elapsed,rows,unsigned(mode),lighting.settings.shadows.enabled,lighting.geometry.states.size(),lighting.geometry.receivers,selected,characters,inputs,
            r.found,r.sun[0],r.sun[1],r.sun[2],DWORD(r.result),DWORD(replay),r.result==S_OK && SUCCEEDED(replay));
    }
    // Event indices point to the next draw. Query the native device so a
    // client's clear and the substituted MSAA surfaces are distinguishable.
    void target(IDirect3DDevice9* d,const char* event,DWORD slot=0,IDirect3DSurface9* surface=nullptr,
                DWORD flags=0,DWORD rects=0,float z=0,DWORD stencil=0) {
        if (!targets || !sampling || events>=4096) return;
        ++events;
        auto a=d->lpVtbl;
        IDirect3DSurface9 *current=nullptr,*back=nullptr,*depth=nullptr;
        if (!surface) a->GetRenderTarget(d,slot,&current);
        Com<IDirect3DSurface9> held(current);
        if (!surface) surface=current;
        a->GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back);
        a->GetDepthStencilSurface(d,&depth);
        Com<IDirect3DSurface9> bb(back),ds(depth);
        D3DSURFACE_DESC c{},s{};
        D3DVIEWPORT9 v{};
        a->GetViewport(d,&v);
        IDirect3DBaseTexture9* owner=nullptr;
        if (surface) {
            surface->lpVtbl->GetDesc(surface,&c);
            surface->lpVtbl->GetContainer(surface,IID_IDirect3DBaseTexture9,reinterpret_cast<void**>(&owner));
        }
        Com<IDirect3DBaseTexture9> texture(owner);
        if (depth) depth->lpVtbl->GetDesc(depth,&s);
        const unsigned colorId=id(surface),textureId=id(owner),depthId=id(depth);
        fprintf(targets,"%u,%llu,%u,%s,%lu,%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u,%u,%lu,%lu,%lu,%lu,%lu,%lu,%.9g,%lu\n",
            frame,elapsed,rows,event,slot,colorId,textureId,c.Width,c.Height,UINT(c.Format),UINT(c.MultiSampleType),
            int(surface && surface==back),depthId,s.Width,s.Height,UINT(s.Format),UINT(s.MultiSampleType),
            v.X,v.Y,v.Width,v.Height,flags,rects,z,stencil);
        needSnapshot=true;
    }
    void record(IDirect3DDevice9* d,bool scene,const char* kind,D3DPRIMITIVETYPE type,
                INT base,UINT min,UINT vertices,UINT first,UINT count,UINT stride,
                std::string_view ps,std::string_view vs) {
        if (rows>=4096) return;
        if (needSnapshot) {
            target(d,"draw");
            needSnapshot=false;
        }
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
        auto m=lookupMaterial(ps,vs);
        bool stockGloss=false;
        char info[160]{};
        const char* effect=fullscreenEffect(ps);
        const bool quad=count==2 && (type==D3DPT_TRIANGLELIST || type==D3DPT_TRIANGLESTRIP || type==D3DPT_TRIANGLEFAN);
        UINT third=0,volumes=0;
        D3DSURFACE_DESC source{};
        for (DWORD slot=0;slot<((*effect || quad) ? 3u : 2u);++slot) {
            IDirect3DBaseTexture9* t=nullptr;
            api->GetTexture(d,slot,&t);
            Com<IDirect3DBaseTexture9> texture(t);
            if (t && (*effect || quad)) {
                const auto resource=t->lpVtbl->GetType(t);
                if (resource==D3DRTYPE_VOLUMETEXTURE) volumes|=1u<<slot;
                if (!slot && resource==D3DRTYPE_TEXTURE) {
                    auto* map=reinterpret_cast<IDirect3DTexture9*>(t);
                    map->lpVtbl->GetLevelDesc(map,0,&source);
                }
            }
            if (slot==2) { third=id(t); break; }
            if (slot==1 && m && m->darkSampler && t && t->lpVtbl->GetType(t)==D3DRTYPE_TEXTURE) {
                stockGloss=stockMinifigGloss(t);
                auto* map=reinterpret_cast<IDirect3DTexture9*>(t);
                D3DSURFACE_DESC desc{};
                if (tracedGloss.insert(id(t)).second && SUCCEEDED(map->lpVtbl->GetLevelDesc(map,0,&desc))) {
                    BYTE digest[32]{};
                    char hex[65]{};
                    if (glossDigest(map,desc,digest))
                        for (int k=0;k<32;++k) sprintf_s(hex+2*k,3,"%02x",unsigned(digest[k]));
                    sprintf_s(info,"%ux%u:%u:%u:%lu:%s",desc.Width,desc.Height,UINT(desc.Format),
                              UINT(desc.Pool),desc.Usage,hex);
                }
            }
            fprintf(file,",%u",id(t));
        }
        for (auto key : {D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ZFUNC,D3DRS_ALPHATESTENABLE,
                         D3DRS_ALPHAFUNC,D3DRS_ALPHAREF,D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,
                         D3DRS_DESTBLEND,D3DRS_CULLMODE}) {
            DWORD value=0;
            if (SUCCEEDED(api->GetRenderState(d,key,&value))) fprintf(file,",%lu",value);
            else fputc(',',file);
        }
        if (m && v && i && !base && !min && !first && !offset && !(vd.Usage&D3DUSAGE_DYNAMIC))
            buffers.add(d,v,id(v),id(i),vertices,stride);
        auto category=!m ? "unknown" : m->caster==Caster::skinned ? "skinned" :
                      m->caster==Caster::item ? "item" : "other";
        fprintf(file,",%s,%s,%s",ps.empty()?"":ps.data(),vs.empty()?"":vs.data(),category);
        float xyz[3]{};
        if (m && modelOrigin(d,m->clip,xyz)) fprintf(file,",%.6g,%.6g,%.6g",xyz[0],xyz[1],xyz[2]);
        else fputs(",,,",file);
        fprintf(file,",%d,%s,%d",int(stockGloss),info,int(m && m->reflective()));
        float scale[4]{1};
        if (m && (m->terrain<0 || SUCCEEDED(api->GetPixelShaderConstantF(d,m->terrain,scale,1))))
            fprintf(file,",%.9g",scale[0]);
        else fputc(',',file);
        for (auto key : {D3DRS_FOGENABLE,D3DRS_FOGTABLEMODE,D3DRS_FOGVERTEXMODE,
                         D3DRS_FOGSTART,D3DRS_FOGEND,D3DRS_FOGDENSITY}) {
            DWORD value=0;
            if (FAILED(api->GetRenderState(d,key,&value))) fputc(',',file);
            else if (key==D3DRS_FOGSTART || key==D3DRS_FOGEND || key==D3DRS_FOGDENSITY)
                fprintf(file,",%.9g",std::bit_cast<float>(value));
            else fprintf(file,",%lu",value);
        }
        ReplayState probe{};
        if (m && m->reflective()) {
            probe.material=m;
            probe.captureLighting(d,{.reflections=true});
        }
        if (!*effect && quad && (volumes || (source.Usage & D3DUSAGE_RENDERTARGET))) effect="candidate";
        fprintf(file,",%.9g,%s,%u,%u,%u,%u\n",probe.reflection,effect,third,volumes,source.Width,source.Height);
    }
};
}
