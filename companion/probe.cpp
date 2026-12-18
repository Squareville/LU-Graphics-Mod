// Lucurate companion for client 1.10.64.
#include <windows.h>
#include "../shared/mod_paths.h"
#include <cstdio>
#include <vector>
#include <cstdint>
#include <LUCurate/Main.h>
#include <LUCurate/Linker.h>
#include <LWOGame/LWOGameObject.h>
#include <LWOGame/LWOBaseRenderComponent.h>
#include <Gamebryo/NiNode.h>
#include <Gamebryo/NiGeometry.h>
#include "../shared/fingerprint.h"
#include "../shared/bindings.h"
#include <LWOGame/LWOGameObjInterface.h>
#include <LWOInterface/LWOInterfaceManager.h>
#include <LWOUi/LWOUIInterface.h>
#include <LWOUi/NDUIBaseScene.h>

#include <LWORender/LWORenderInterface.h>
#include "zipgun_emitter.h"

static_assert(offsetof(LWORenderInterface,m_renderManager)==0x64);
static_assert(offsetof(RenderManager,m_particleSystem)==0x168);

namespace zipgun {
static const void* skinnedType;
static Events events;
struct Item { uint64_t id; const NiNode* node; bool fired=false; float origin[3]{}; Shield shield{}; };
struct Scene {
    std::vector<Item> items;
    std::vector<Actor> actors;
    void bind() {
        for (auto& item:items) {
            const NiAVObject* node=item.node;
            for (int d=0;node && d<64;++d,node=node->m_pkParent) {
                auto it=std::find_if(actors.begin(),actors.end(),[&](auto& a){return a.root==node;});
                if (it!=actors.end()) { it->attach(item.id); break; }
            }
        }
    }
};
}

namespace knight {
static bool supported;
static std::vector<Playback> previous,next;
struct Sword { uint64_t id; const NiNode* node; uint64_t effect; float frame,rate; unsigned matches; };

static bool supportedClient() {
    auto base=reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    return nt->FileHeader.TimeDateStamp==0x4e9f065d && nt->OptionalHeader.SizeOfImage==0x1718000;
}

static bool sample(LWOInterfaceManager* mgr,std::vector<Sword>& swords,zipgun::Scene& scene) {
    auto render=static_cast<LWORenderInterface*>(mgr->GetInterface(eInterfaceIdentifier::LWORenderInterface));
    if (!render || !render->m_renderManager) return false;
    auto system=static_cast<const System*>(render->m_renderManager->m_particleSystem);
    if (!system) return false;
    unsigned budget=65536;
    auto report=[&](const Effect& effect,const Emitter& e) {
        if (effect.node) {
            for (auto& item:scene.items) item.shield.observe(effect,e);
        } else if (!scene.items.empty()) {
            auto id=zipgun::events.trigger(effect.id,e,scene.actors);
            if (id) for (auto& item:scene.items) if (item.id==id) {
                item.fired=true;
                memcpy(item.origin,e.position,sizeof item.origin);
            }
        }
        // The parent ID is unset on equipped swords. Match their render root.
        for (auto& sword:swords) {
            if (effect.node!=sword.node || !primary(e)) continue;
            ++sword.matches;
            sword.effect=effect.id;
            sword.frame=e.frame;
            sword.rate=e.rate;
        }
    };
    return walk(system->groups.parent,0,budget,report);
}

static void follow(LWOInterfaceManager* mgr,std::vector<Sword>& swords,zipgun::Scene& scene,void* ctx,lot::TransformReport transform,lot::EmitterReport emit) {
    bool valid=false;
    zipgun::events.begin();
    if (supported && (!swords.empty() || !scene.items.empty())) {
        __try { valid=sample(mgr,swords,scene); }
        __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
                 EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
            supported=false;
        }
    }
    if (valid) for (auto& actor:scene.actors) {
        if (!actor.item || actor.ambiguous) continue;
        for (auto& item:scene.items) if (item.id==actor.item) {
            if (item.shield.active()) emit(ctx,item.id,"loc_ranged1",1.f);
            // Detached VFX use the character's facing at spawn, independent of hand animation.
            auto& world=static_cast<const NiNode*>(actor.root)->m_kWorld;
            lot::Transform t{};
            memcpy(t.rotation,world.m_Rotate.m_pEntry,sizeof t.rotation);
            memcpy(t.position,item.origin,sizeof t.position);
            t.scale=1;
            transform(ctx,item.id,7516,"ripple_gun_blast",false,t);
            emit(ctx,item.id,"ripple_gun_blast",item.fired ? 1.f : 0.f);
        }
    }
    auto now=GetTickCount64();
    next.clear();
    if (valid) for (const auto& s:swords) {
        if (s.matches!=1) continue;
        auto& state=next.emplace_back();
        for (const auto& old:previous)
            if (old.object==s.id) { state=old; break; }
        float weight=state.update(s.id,s.effect,s.frame,s.rate,now);
        if (state.playing) emit(ctx,s.id,"knight_lvl3_sword",weight);
    }
    previous.swap(next);
}
}

static_assert(offsetof(LWOGameObject, templateId)==0xac);
static_assert(offsetof(LWOBaseRenderComponent, m_node)==0x48);
static HANDLE output=INVALID_HANDLE_VALUE;

static void emit(const char* line) {
    DWORD written;
    WriteFile(output,line,DWORD(strlen(line)),&written,nullptr);
}

// Gamebryo type descriptor returned by the SDK's named NiObject function.
struct Type { const char* name; const Type* base; };
using GetType=const Type* (__thiscall*)(NiObject*);
static GetType getType;
static HANDLE graph=INVALID_HANDLE_VALUE;
static_assert(sizeof(NiPoint3)==12);

// Test the renderer-data hypothesis against the actual D3D bindings.
// Compare pointer values only. Never call through a suspected COM pointer.
struct StreamChip { unsigned index; void* block; const void* buffer; unsigned offset; };
struct BufferData {
    void* type;
    unsigned flags;
    void* group;
    unsigned fvf;
    void* declaration;
    unsigned software,vertices,capacity,streams;
    unsigned* strides;
    StreamChip** chips;
    unsigned indices,indexBytes;
    const void* ib;
};
struct Capture { void* context; lot::Report report; lot::Stats* stats; bool hash; lot::PathReport paths; lot::TransformReport transforms=nullptr; lot::EmitterReport emitter=nullptr; zipgun::Shield* shield=nullptr; };
static DWORD clientThread;

static void inspectMesh(NiGeometry* mesh,LWOGameObject* owner,Capture& capture,const lot::Node* leaf) {
    auto& stats=*capture.stats;
    ++stats.meshes;
    // Lucurate declares m_spModelData after property and effect state.
    NiGeometryData* data=nullptr;
    memcpy(&data,reinterpret_cast<const char*>(mesh)+sizeof(NiAVObject)+2*sizeof(void*),sizeof data);
    if (!data || !data->ext0) return;
    ++stats.data;
    auto buffers=reinterpret_cast<const BufferData*>(data->ext0);
    if (buffers->streams<1 || buffers->streams>16 ||
        buffers->vertices!=data->GetVertexCount() || !buffers->chips || !buffers->strides) return;
    auto stream=buffers->chips[0];
    if (!stream || !stream->buffer || !buffers->ib || !buffers->strides[0]) return;
    ++stats.streams;
    lot::Binding binding{owner->GetObjectID(),owner->templateId,data->GetVertexCount(),
        stream->buffer,buffers->ib,buffers->strides[0],0};
    if (capture.hash && data->GetVertices()) binding.hash=lot::fingerprint(data->GetVertices(),binding.vertices,sizeof(NiPoint3));
    if (capture.paths) capture.paths(capture.context,binding,leaf);
    else capture.report(capture.context,binding);
}

static void walk(NiAVObject* object,unsigned depth,unsigned& remaining,
                 LWOGameObject* owner,ULONGLONG tick,Capture* capture=nullptr,const lot::Node* parent=nullptr) {
    if (!object || !remaining || depth>64) return;
    --remaining;
    if (capture && capture->transforms) {
        if (capture->shield && object->m_kName.m_kHandle && !_stricmp(object->m_kName.m_kHandle,"loc_ranged1"))
            capture->shield->node=object;
        auto& w=object->m_kWorld;
        lot::Transform t{};
        memcpy(t.rotation,w.m_Rotate.m_pEntry,sizeof t.rotation);
        t.position[0]=w.m_Translate.x;
        t.position[1]=w.m_Translate.y;
        t.position[2]=w.m_Translate.z;
        t.scale=w.m_fScale;
        if (!capture->transforms(capture->context,owner->GetObjectID(),owner->templateId,
                object->m_kName.m_kHandle,depth==0,t)) return;
    }
    auto type=getType(object);
    bool named=capture && capture->paths;
    lot::Node entry{parent,named ? object->m_kName.m_kHandle : nullptr,false};
    bool node=false,geometry=false;
    for (unsigned n=0;type && n<32;++n,type=type->base) {
        if (named && !strcmp(type->name,"NiLODNode")) entry.lod=true;
        if (!strcmp(type->name,"NiNode")) {node=true; break;}
        if (!strcmp(type->name,"NiGeometry")) {geometry=true; break;}
    }
    if (node) {
        auto& c=static_cast<NiNode*>(object)->m_kChildren;
        if (!c.m_pBase || c.m_usSize>c.m_usMaxSize) return;
        for (unsigned i=0;i<c.m_usSize && remaining;++i) {
            NiAVObject* child=c.m_pBase[i];
            if (child && child->m_pkParent==object) walk(child,depth+1,remaining,owner,tick,capture,&entry);
        }
        return;
    }
    if (!geometry || (capture && capture->transforms)) return;
    auto mesh=static_cast<NiGeometry*>(object);
    if (capture) { inspectMesh(mesh,owner,*capture,&entry); return; }
    unsigned count=mesh->GetVertexCount();
    auto positions=mesh->GetVertices();
    if (!positions || !count) return;
    const auto& p=object->m_kWorld.m_Translate;
    char row[240];
    int size=sprintf_s(row,"%llu,%llu,%d,%u,%u,%016llx,%.9g,%.9g,%.9g\n",tick,
        owner->GetObjectID(),owner->templateId,depth,count,
        lot::fingerprint(positions,count,sizeof(NiPoint3)),p.x,p.y,p.z);
    DWORD written;
    WriteFile(graph,row,size,&written,nullptr);
}

static void snapshot(NiNode* root,LWOGameObject* owner,ULONGLONG tick) {
    // An incompatible SDK layout disables this optional diagnostic.
    if (!getType || graph==INVALID_HANDLE_VALUE) return;
    __try {
        unsigned remaining=8192;
        walk(root,0,remaining,owner,tick);
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
               EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        getType=nullptr;
        emit("# graph disabled: SDK layout mismatch\n");
    }
}

// Lucurate supplies both objects on the client thread. Never keep either pointer.
struct Probe : LWOBaseRenderComponent {
    void started(LWOGameObject* owner) {
        if (!owner || owner!=m_parentObject) return;
        clientThread=GetCurrentThreadId();
        if (output==INVALID_HANDLE_VALUE) return;
        auto tick=GetTickCount64();
        char position[128]=",,";
        if (m_node) {
            snapshot(m_node,owner,tick);
            const auto& p=m_node->m_kWorld.m_Translate;
            sprintf_s(position,"%.9g,%.9g,%.9g",p.x,p.y,p.z);
        }
        char row[256];
        sprintf_s(row,"%llu,%llu,%d,%d,%s\n",tick,owner->GetObjectID(),
                  owner->templateId,GetComponentId(),position);
        emit(row);
    }
};

static void inspectRoot(NiNode* node,LWOGameObject* owner,Capture& capture) {
    __try {
        unsigned remaining=8192;
        ++capture.stats->roots;
        walk(node,0,remaining,owner,0,&capture);
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
               EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        ++capture.stats->faults;
    }
}

using Manager=LWOInterfaceManager* (__stdcall*)();
using Map=const stlp::unordered_map<LWOOBJID,LWOGameObject*>& (__thiscall*)(LWOGameObjInterface*);
static Manager manager;
static Map objectMap;
static const void* renderType;

// Use the SDK's protected accessors on the actual UI and scene objects.
struct UiAccess : LWOUIInterface {
    static auto active(LWOUIInterface* ui) { return (ui->*&UiAccess::GetUIManager)(); }
};
struct SceneAccess : NDUIBaseScene {
    static const char* name(NDUIBaseScene* scene) { return scene->*&SceneAccess::m_SceneName; }
};

extern "C" __declspec(dllexport) int __cdecl LotFrontendActive() {
    if (!manager || GetCurrentThreadId()!=clientThread) return -1;
    __try {
        auto mgr=manager();
        if (!mgr) return -1;
        auto ui=static_cast<LWOUIInterface*>(mgr->GetInterface(eInterfaceIdentifier::LWOUIInterface));
        auto active=ui ? UiAccess::active(ui) : nullptr;
        if (!active) return -1;
        unsigned remaining=256; // Bound traversal during UI teardown, as for component lists.
        for (auto entry:active->m_activeScenes) {
            if (!remaining--) return -1;
            if (!entry) continue;
            auto name=SceneAccess::name(static_cast<NDUIBaseScene*>(entry));
            if (name && (!_stricmp(name,"LoginScreen") || !_stricmp(name,"CharacterSelection") ||
                         !_stricmp(name,"CharacterCreation"))) return 1;
        }
        return 0;
    } __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
               EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return -1; }
}

static int visitLive(Capture& capture) {
    auto mgr=manager();
    if (!mgr) return 2;
    auto api=static_cast<LWOGameObjInterface*>(mgr->GetInterface(eInterfaceIdentifier::LWOGameObjInterface));
    if (!api) return 3;
    const auto& live=objectMap(api);
    std::vector<knight::Sword> swords;
    zipgun::Scene scene;
    bool track=capture.emitter && knight::supported && zipgun::skinnedType;
    auto limit=live.size();
    if (limit>100000) return 4;
    for (const auto& entry:live) {
        if (!limit--) return 5;
        auto obj=entry.second;
        if (!obj || entry.first!=obj->GetObjectID()) continue;
        ++capture.stats->objects;
        if (obj->componentList.size()>256) continue;
        for (auto component:obj->componentList) {
            if (!component) continue;
            const void* type=nullptr;
            memcpy(&type,component,sizeof type);
            if (track && (type==zipgun::skinnedType || (type==renderType && (obj->isCharacter || obj->templateId==1)))
                && component->m_parentObject==obj) {
                if (auto root=static_cast<LWOBaseRenderComponent*>(component)->m_node) {
                    auto& p=root->m_kWorld.m_Translate;
                    scene.actors.push_back({root,p.x,p.y,p.z});
                }
            }
            if (type!=renderType || component->m_parentObject!=obj) continue;

            auto node=static_cast<LWOBaseRenderComponent*>(component)->m_node;
            if (capture.emitter && node && obj->templateId==7393)
                swords.push_back({obj->GetObjectID(),node});
            if (track && node && obj->templateId==7516) {
                scene.items.push_back({obj->GetObjectID(),node});
                capture.shield=&scene.items.back().shield;
            }
            if (node) inspectRoot(node,obj,capture);
            capture.shield=nullptr;
        }
    }
    if (capture.emitter) {
        scene.bind();
        knight::follow(mgr,swords,scene,capture.context,capture.transforms,capture.emitter);
    }
    return 0;
}

static int visit(void* context,lot::Report report,lot::Stats* stats,bool hash,lot::PathReport paths=nullptr,lot::TransformReport transforms=nullptr,lot::EmitterReport emitter=nullptr) {
    if (!getType || !manager || !objectMap || !renderType || (!report && !paths && !transforms) || !stats) return 1;
    if (GetCurrentThreadId()!=clientThread) return 6;
    Capture capture{context,report,stats,hash,paths,transforms,emitter};
    __try { return visitLive(capture); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
             EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return 7; }
}

extern "C" __declspec(dllexport) int __cdecl VisitLotLights(void* context,lot::TransformReport callback,lot::Stats* stats,lot::EmitterReport emitter) {
    return visit(context,nullptr,stats,false,nullptr,callback,emitter);
}
extern "C" __declspec(dllexport) int __cdecl VisitLotTransforms(void* context,lot::TransformReport callback,lot::Stats* stats) {
    return visit(context,nullptr,stats,false,nullptr,callback);
}
extern "C" __declspec(dllexport) int __cdecl VisitLotBuffers(void* context,lot::Report report,lot::Stats* stats) {
    return visit(context,report,stats,true);
}
extern "C" __declspec(dllexport) int __cdecl VisitLotOwners(void* context,lot::Report report,lot::Stats* stats) {
    return visit(context,report,stats,false);
}
extern "C" __declspec(dllexport) int __cdecl VisitLotHierarchy(void* context,lot::PathReport paths,lot::Stats* stats) {
    return visit(context,nullptr,stats,false,paths);
}

BOOL WINAPI DllMain(HMODULE, DWORD reason, LPVOID) {
    if (reason==DLL_PROCESS_ATTACH) {
        lc_modinfo info(L"LUGraphics",L"LU Graphics");
        lucurate_register_mod(&info);
    }
    return TRUE;
}

static void openDiagnostics() {
    wchar_t path[MAX_PATH];
    if (!lu::debugPath(path,true) || GetPrivateProfileIntW(L"Logging",L"LogObjects",0,path)!=1) return;
    auto name=lu::logsPath(path,wcsrchr(path,L'\\')+1);
    if (!name) return;
    auto start=GetTickCount64();
    swprintf_s(name,MAX_PATH-(name-path),L"LU-lots-%lu-%llu.csv",GetCurrentProcessId(),start);
    output=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (output==INVALID_HANDLE_VALUE) return;
    emit("tick,object,lot,render,x,y,z\n");
    if (!getType) return;
    swprintf_s(name,MAX_PATH-(name-path),L"LU-graph-%lu-%llu.csv",GetCurrentProcessId(),start);
    graph=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (graph!=INVALID_HANDLE_VALUE) {
        const char header[]="tick,object,lot,depth,vertices,xyzHash,x,y,z\n";
        DWORD written;
        WriteFile(graph,header,sizeof header-1,&written,nullptr);
    }
}

// Live ownership needs the startup thread ID even with all logging disabled.
void __stdcall ModMain() {
    try {
        Lucurate::request_add_epilogue("LWOBaseRenderComponent::Startup",&Probe::started);
    } catch (...) { return; }
    try {
        getType=reinterpret_cast<GetType>(Lucurate::internal_linker_fetch("NiObject::GetStreamableRTTI"));
        manager=reinterpret_cast<Manager>(Lucurate::internal_linker_fetch("LWOInterfaceManager::Get"));
        objectMap=reinterpret_cast<Map>(Lucurate::internal_linker_fetch("LWOGameObjInterface::GetObjectMap"));
        renderType=reinterpret_cast<const void*>(Lucurate::internal_linker_fetch("LWOBaseRenderComponent::vftable"));
    } catch (...) {
        getType=nullptr;
    }
    knight::supported=knight::supportedClient();
    if (knight::supported) try {
        zipgun::skinnedType=reinterpret_cast<const void*>(Lucurate::internal_linker_fetch("LWOSkinnedRenderComponent::vftable"));
    } catch (...) { zipgun::skinnedType=nullptr; }
    openDiagnostics();
}
