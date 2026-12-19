#pragma once
#include "lighting.h"
#include "fullscreen.h"
#include "trace_vertices.h"
#include "visibility.h"
#include "../shared/rigid_trace.h"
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
    FILE* rigid=nullptr;
    FILE* opacity=nullptr;
    struct Prediction {
        unsigned row,passEnd;
        uint64_t object;
        int lot;
        lot::Range range;
        D3DMATRIX world;
        lot::Pass common,brick;
    };
    std::unordered_multimap<uint64_t,Prediction> predictions;
    unsigned rigidRow=0;
    static const char* label(lot::Pass pass) {
        switch (pass) {
            case lot::Pass::opaque:return "opaque";
            case lot::Pass::blend:return "blend";
            case lot::Pass::test:return "test";
            default:return "unknown";
        }
    }
    lot::VisitRigid inspectRigid=nullptr;
    struct Observed {
        unsigned draw;
        lot::Range range;
        D3DMATRIX world;
        bool pose;
        int blend,test,write,depth;
    };
    std::unordered_multimap<uint64_t,Observed> actual;
    static uint64_t pairKey(unsigned vb,unsigned ib) { return (uint64_t(vb)<<32)|ib; }
    // Resolve from draw to leaf once the late blended submissions are in.
    // Keep both distances so shared meshes can be audited without a guessed cutoff.
    void finishOpacity() {
        if (opacity) for (const auto& [key,a]:actual) {
            auto [it,end]=predictions.equal_range(key);
            if (it==end) continue;
            const Prediction* closest=nullptr;
            float error=-1,second=-1;
            for (;it!=end;++it) {
                const auto& p=it->second;
                if (!a.pose || !(p.range==a.range)) continue;
                float e=0;
                for (int i=0;i<4;++i) for (int j=0;j<3;++j)
                    e=std::max(e,std::abs(a.world.m[i][j]-p.world.m[i][j]));
                if (error<0 || e<error) {
                    second=error; error=e; closest=&p;
                } else if (second<0 || e<second) second=e;
            }
            const bool unique=closest && error!=second;
            auto gpu=lot::observed(a.blend,a.test,a.write,a.depth);
            auto prediction=unique ? closest->common : lot::Pass::unknown;
            int agrees=prediction==lot::Pass::unknown || gpu==lot::Pass::unknown ? -1 : int(prediction==gpu);
            fprintf(opacity,"%u,%u,%d,%llu,%d,%d,%.9g,%.9g,%s,%s,%s,%d,%d,%d,%d,%d\n",
                frame,a.draw,unique ? int(closest->row) : -1,unique ? closest->object : 0ull,
                unique ? closest->lot : -1,unique ? int(a.draw>=closest->passEnd) : -1,error,second,
                label(prediction),label(unique ? closest->brick : lot::Pass::unknown),label(gpu),agrees,
                a.blend,a.test,a.write,a.depth);
        }
        if (opacity && fflush(opacity)) { fclose(opacity); opacity=nullptr; }
        predictions.clear();
        rigidRow=0;
    }
    FILE* mailbox=nullptr;
    lot::VisitMailbox inspectMailbox=nullptr;
    std::vector<BufferKey> submitted;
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
    struct MailFrame { DrawTrace& trace; const Lighting& lighting; };
    static bool __cdecl wantRigid(void* context,int lotId) {
        auto db=static_cast<MailFrame*>(context)->lighting.geometry.catalog;
        if (!db) return false;
        auto it=db->objects.find(lotId);
        return it!=db->objects.end() &&
            (it->second.group==Group::misc || it->second.group==Group::smashables);
    }
    static void __cdecl observeRigid(void* context,const lot::RigidSample& s) {
        auto& [t,lighting]=*static_cast<MailFrame*>(context);
        const auto& geo=lighting.geometry;
        const auto& shadow=lighting.shadow.report;
        const auto& v=s.visibility;
        const auto& b=v.mesh;
        const auto& r=s.range;
        const auto& w=v.world;
        auto vb=t.id(b.vb),ib=t.id(b.ib);
        auto group=geo.catalog->objects.at(b.lot).group;
        int camera=geo.draws.empty() ? -1 : overlapsView(v.sphere,geo.view,geo.projection);
        int light=shadow.mapDrawn ? overlapsView(v.sphere,geo.view,shadow.viewToShadow) : -1;
        D3DMATRIX world{};
        bool pose=mailboxWorld(w,world);
        bool candidate=pose && !strcmp(s.status,"ok") && !s.blocked && v.hiddenAncestor<0 &&
            !(v.flags&1) && camera==0 && light==1 && lighting.settings.shadows.groups.allows(group);
        // Compare by buffer pair first. Keep the raw residual and runner-up
        // instead of assuming a tolerance or assigning a shared VB to one LOT.
        int pairs=0,exact=0,best=-1,match=-1;
        float error=-1,second=-1;
        auto [it,end]=t.actual.equal_range(pairKey(vb,ib));
        for (;it!=end;++it) {
            const auto& a=it->second;
            ++pairs;
            exact+=a.range==r;
            if (!pose || !a.pose || a.range.start!=r.start) continue;
            float e=0;
            for (int i=0;i<4;++i) for (int j=0;j<3;++j)
                e=std::max(e,std::abs(a.world.m[i][j]-world.m[i][j]));
            if (error<0 || e<error) {
                second=error; error=e; best=int(a.draw);
                match=!strcmp(s.status,"ok") ? int(a.range==r) : -1;
            } else if (second<0 || e<second) second=e;
        }
        fprintf(t.rigid,"%u,%llu,%u,%llu,%d,%s,%u,%s,%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u,%u,%u",
                t.frame,t.elapsed,t.rows,b.object,b.lot,groupNames[unsigned(group)],v.depth,s.status,
                vb,ib,s.streams,s.total,r.vertices,r.type,r.base,r.start,r.primitives,r.stride,s.indexBytes,s.ranges,s.part);
        fprintf(t.rigid,",%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.9g,%.9g",
                v.flags,v.hiddenAncestor,v.lodChild,v.activeChild,int(s.blocked),camera,light,int(candidate),
                pairs,exact,best,match,error,second);
        for (float p:w.position) fprintf(t.rigid,",%.9g",p);
        fprintf(t.rigid,",%.9g",w.scale);
        for (auto& axis:w.rotation) for (float p:axis) fprintf(t.rigid,",%.9g",p);
        const auto& o=s.opacity;
        auto common=lot::predict(o),brick=lot::predict(o,true);
        fprintf(t.rigid,",%u,%d,%d,%d,%d,%d,%.9g,%d,%d,%d,%.9g,%.9g,%.9g,%s,%s\n",
            t.rigidRow,int(o.valid),int(o.state),o.local.alpha,o.local.reference,o.local.z,o.local.material,
            o.resolved.alpha,o.resolved.reference,o.resolved.z,o.resolved.material,o.fade,o.brick,label(common),label(brick));
        if (t.opacity && pose && !strcmp(s.status,"ok") && !s.blocked && v.hiddenAncestor<0 && !(v.flags&1))
            t.predictions.emplace(pairKey(vb,ib),Prediction{t.rigidRow,t.rows,b.object,b.lot,r,world,common,brick});
        ++t.rigidRow;
    }
    static void __cdecl observeMailbox(void* context,const lot::Visibility& row) {
        auto& [t,lighting]=*static_cast<MailFrame*>(context);
        const auto& geo=lighting.geometry;
        const auto& shadow=lighting.shadow.report;
        const auto& b=row.mesh;
        const bool buffered=b.vb && b.ib;
        int draws=-1,replay=-1,selected=-1;
        if (buffered) {
            const BufferKey key{uintptr_t(b.vb),uintptr_t(b.ib),b.vertices,b.stride};
            draws=int(std::count(t.submitted.begin(),t.submitted.end(),key));
            replay=selected=0;
            for (size_t i=0;i<geo.states.size();++i) {
                const auto& s=geo.states[i];
                if (s.vb.get()!=b.vb || s.ib.get()!=b.ib || s.stride!=b.stride ||
                    geo.draws[i].vertex_count!=b.vertices) continue;
                ++replay;
                selected+=s.selected;
            }
        }
        int camera=geo.draws.empty() ? -1 : overlapsView(row.sphere,geo.view,geo.projection);
        int light=shadow.mapDrawn ? overlapsView(row.sphere,geo.view,shadow.viewToShadow) : -1;
        const auto& w=row.world;
        fprintf(t.mailbox,"%u,%llu,%u,%llu,%d,%u,%u,%u,%u,%u,%d,%d,%d,%d",
                t.frame,t.elapsed,t.rows,b.object,b.lot,row.depth,b.vertices,t.known(b.vb),t.known(b.ib),
                b.stride,int(buffered),row.hiddenAncestor,row.lodChild,row.activeChild);
        const int extra=buffered && b.vertices==991 &&
            std::find(shadow.independent.begin(),shadow.independent.end(),b.object)!=shadow.independent.end();
        fprintf(t.mailbox,",%u,%d,%d,%d,%d,%d,%d,%d",row.flags,camera,light,draws,replay,selected,
                shadow.mapDrawn && buffered ? selected+extra : -1,extra);
        for (float v:row.sphere) fprintf(t.mailbox,",%.9g",v);
        for (float v:w.position) fprintf(t.mailbox,",%.9g",v);
        fprintf(t.mailbox,",%.9g",w.scale);
        for (auto& axis:w.rotation) for (float v:axis) fprintf(t.mailbox,",%.9g",v);
        fputc('\n',t.mailbox);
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
        if (opacity) fclose(opacity);
        opacity=nullptr;
        predictions.clear();
        rigidRow=0;
        if (rigid) fclose(rigid);
        rigid=nullptr;
        inspectRigid=nullptr;
        actual.clear();
        if (mailbox) fclose(mailbox);
        mailbox=nullptr;
        inspectMailbox=nullptr;
        submitted.clear();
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
            auto rigidFn=GetProcAddress(mod,"VisitRigidOpacity");
            if (rigidFn && swprintf_s(path,L"%sLU-rigid-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
                !_wfopen_s(&rigid,path,L"wbx")) {
                static_assert(sizeof(rigidFn)==sizeof(inspectRigid));
                std::memcpy(&inspectRigid,&rigidFn,sizeof(rigidFn));
                fputs("frame,ms,passEnd,object,lot,group,depth,status,vb,ib,streams,total,vertices,type,base,start,"
                      "primitives,stride,indexBytes,ranges,part,flags,hiddenAncestor,lodChild,activeChild,blocked,"
                      "camera,shadow,candidate,pairs,exact,bestDraw,match,error,second,x,y,z,scale,"
                      "r00,r01,r02,r10,r11,r12,r20,r21,r22,rigidRow,valid,state,alphaFlags,alphaRef,zFlags,material,"
                      "stateAlpha,stateRef,stateZ,stateMaterial,fade,brickAlpha,predicted,brickPredicted\n",rigid);
                if (swprintf_s(path,L"%sLU-opacity-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
                    !_wfopen_s(&opacity,path,L"wbx"))
                    fputs("frame,draw,rigidRow,object,lot,late,error,second,predicted,brickPredicted,observed,"
                          "agrees,blend,alphaTest,write,depth\n",opacity);
            }
            auto observer=GetProcAddress(mod,"VisitMailboxVisibility");
            if (observer && swprintf_s(path,L"%sLU-mailbox-%lu-%llu.csv",dir,GetCurrentProcessId(),start)>=0 &&
                !_wfopen_s(&mailbox,path,L"wbx")) {
                static_assert(sizeof(observer)==sizeof(inspectMailbox));
                std::memcpy(&inspectMailbox,&observer,sizeof(observer));
                fputs("frame,ms,passEnd,object,lot,depth,vertices,vb,ib,stride,buffered,hiddenAncestor,lodChild,activeChild,"
                      "flags,camera,shadow,draws,replay,selected,mapSubmissions,independent,cx,cy,cz,radius,x,y,z,scale,"
                      "r00,r01,r02,r10,r11,r12,r20,r21,r22\n",mailbox);
            }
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
            finishOpacity();
            submitted.clear();
            actual.clear();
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
        if (!sampling) return;
        if (inspectRigid) {
            MailFrame sample{*this,lighting};
            lot::Stats stats{};
            int status=inspectRigid(&sample,wantRigid,observeRigid,&stats);
            fprintf(rigid,"# frame=%u passEnd=%u status=%d objects=%u roots=%u faults=%u\n",
                    frame,rows,status,stats.objects,stats.roots,stats.faults);
            if (fflush(rigid) || status || stats.faults) inspectRigid=nullptr;
        }
        if (inspectMailbox) {
            MailFrame sample{*this,lighting};
            lot::Stats stats{};
            int status=inspectMailbox(&sample,observeMailbox,&stats);
            fprintf(mailbox,"# frame=%u passEnd=%u status=%d objects=%u roots=%u meshes=%u streams=%u faults=%u\n",
                    frame,rows,status,stats.objects,stats.roots,stats.meshes,stats.streams,stats.faults);
            if (fflush(mailbox) || stats.faults) inspectMailbox=nullptr;
        }
        if (!shadows) return;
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
        if (inspectMailbox && scene && v && i)
            submitted.push_back({uintptr_t(v),uintptr_t(i),vertices,stride});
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
        int blend=-1,test=-1,write=-1,depth=-1;
        for (auto key : {D3DRS_ZENABLE,D3DRS_ZWRITEENABLE,D3DRS_ZFUNC,D3DRS_ALPHATESTENABLE,
                         D3DRS_ALPHAFUNC,D3DRS_ALPHAREF,D3DRS_ALPHABLENDENABLE,D3DRS_SRCBLEND,
                         D3DRS_DESTBLEND,D3DRS_CULLMODE}) {
            DWORD value=0;
            if (SUCCEEDED(api->GetRenderState(d,key,&value))) {
                fprintf(file,",%lu",value);
                if (key==D3DRS_ALPHABLENDENABLE) blend=int(value);
                if (key==D3DRS_ALPHATESTENABLE) test=int(value);
                if (key==D3DRS_ZWRITEENABLE) write=int(value);
                if (key==D3DRS_ZENABLE) depth=int(value);
            }
            else fputc(',',file);
        }
        if (m && v && i && !base && !min && !first && !offset && !(vd.Usage&D3DUSAGE_DYNAMIC))
            buffers.add(d,v,id(v),id(i),vertices,stride);
        auto category=!m ? "unknown" : m->caster==Caster::skinned ? "skinned" :
                      m->caster==Caster::item ? "item" : "other";
        fprintf(file,",%s,%s,%s",ps.empty()?"":ps.data(),vs.empty()?"":vs.data(),category);
        float xyz[3]{};
        D3DMATRIX matrix{};
        bool pose=m && modelOrigin(d,m->clip,xyz,inspectRigid ? &matrix : nullptr);
        if (inspectRigid && scene && v && i)
            actual.emplace(pairKey(id(v),id(i)),Observed{rows-1,
                {unsigned(type),base,min,vertices,first,count,offset,stride},matrix,pose,blend,test,write,depth});
        if (pose) fprintf(file,",%.6g,%.6g,%.6g",xyz[0],xyz[1],xyz[2]);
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
