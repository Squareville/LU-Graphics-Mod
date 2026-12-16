// Optional Lucurate ownership provider for Wonderland 1.10.64. No dependency in d3d9.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <LUCurate/Main.h>
#include <LUCurate/Linker.h>
#include <LWOGame/LWOGameObject.h>
#include <LWOGame/LWOBaseRenderComponent.h>
#include <Gamebryo/NiNode.h>
#include <Gamebryo/NiGeometry.h>
#include "fingerprint.h"
#include "bindings.h"
#include <LWOGame/LWOGameObjInterface.h>
#include <LWOInterface/LWOInterfaceManager.h>
#include <LWOUi/LWOUIInterface.h>
#include <LWOUi/NDUIBaseScene.h>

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
struct Capture { void* context; lot::Report report; lot::Stats* stats; bool hash; lot::PathReport paths; lot::TransformReport transforms=nullptr; };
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
            if (type!=renderType || component->m_parentObject!=obj) continue;
            auto node=static_cast<LWOBaseRenderComponent*>(component)->m_node;
            if (node) inspectRoot(node,obj,capture);
        }
    }
    return 0;
}

static int visit(void* context,lot::Report report,lot::Stats* stats,bool hash,lot::PathReport paths=nullptr,lot::TransformReport transforms=nullptr) {
    if (!getType || !manager || !objectMap || !renderType || (!report && !paths && !transforms) || !stats) return 1;
    if (GetCurrentThreadId()!=clientThread) return 6;
    Capture capture{context,report,stats,hash,paths,transforms};
    __try { return visitLive(capture); }
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION ?
             EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return 7; }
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
        lc_modinfo info(L"LotProbe",L"LU Graphics");
        lucurate_register_mod(&info);
    }
    return TRUE;
}

static void openDiagnostics() {
    wchar_t path[MAX_PATH];
    auto n=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!n || n>=MAX_PATH) return;
    auto name=wcsrchr(path,L'\\');
    if (!name || MAX_PATH-(++name-path)<48) return;
    wcscpy_s(name,MAX_PATH-(name-path),L"LU-Graphics.ini");
    if (GetPrivateProfileIntW(L"Shadows",L"LogObjects",0,path)!=1) return;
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
    openDiagnostics();
}
