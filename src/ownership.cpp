#include "geometry.h"
#include <cstdio>
#include <charconv>
#include <fstream>
#include <filesystem>
#include <set>
#include <algorithm>

namespace lu {
namespace {
using Keys=std::set<std::string>;
std::string normalize(std::string key) {
    for (auto& c:key) {
        if (c=='/') c='\\';
        else if (c>='A' && c<='Z') c+='a'-'A';
    }
    key.erase(std::unique(key.begin(),key.end(),[](char a,char b){return a=='\\' && b==a;}),key.end());
    return key;
}
Keys readKeys(const wchar_t* ini,const wchar_t* section) {
    Keys result;
    std::vector<wchar_t> lines(32768);
    DWORD size=DWORD(lines.size());
    if (GetPrivateProfileSectionW(section,lines.data(),size,ini)>=size-2) return {};
    for (auto p=lines.data();*p;p+=wcslen(p)+1) {
        auto eq=wcschr(p,L'=');
        if (!eq || (_wcsicmp(eq+1,L"true") && wcscmp(eq+1,L"1"))) continue;
        char key[1024];
        int n=WideCharToMultiByte(CP_UTF8,0,p,int(eq-p),key,sizeof key,nullptr,nullptr);
        if (n) result.insert(normalize(std::string(key,n)));
    }
    return result;
}
}

void Catalog::load(const wchar_t* ini) {
    std::wstring dir(ini);
    dir.resize(dir.find_last_of(L"\\/")+1);
    report=dir+L"logs\\LU-Inspect.txt";
    for (const auto& key:readKeys(ini,L"MiscMesh")) {
        auto sep=key.find('\\');
        if (sep==key.npos || sep+1==key.size() || key.find('\\',sep+1)!=key.npos) continue;
        int id=0;
        auto end=key.data()+sep;
        auto parsed=std::from_chars(key.data(),end,id);
        if (parsed.ec==std::errc{} && parsed.ptr==end && id>0)
            meshes[id].push_back(key.substr(sep+1));
    }
    auto misc=readKeys(ini,L"MiscLOT");
    auto include=readKeys(ini,L"IncludeLOT"),exclude=readKeys(ini,L"ExcludeLOT");
    auto add=readKeys(ini,L"IncludeAsset"),remove=readKeys(ini,L"ExcludeAsset");
    std::ifstream input((dir+L"data\\objects.tsv").c_str());
    std::string row;
    while (std::getline(input,row)) {
        auto a=row.find('\t'),b=row.find('\t',a+1),c=row.find('\t',b+1);
        if (a==row.npos || b==row.npos || c==row.npos) continue;
        auto key=row.substr(0,a),category=row.substr(a+1,b-a-1);
        int id=atoi(key.c_str());
        if (id<=0) continue;
        LotInfo info{Group::other,row.substr(b+1,c-b-1),row.substr(c+1)};
        for (unsigned i=1;i<=unsigned(Group::misc);++i)
            if (category==groupNames[i]) info.group=Group(i);
        auto asset=normalize(info.asset);
        if (exclude.contains(key)) info.group=Group::exclude;
        else if (include.contains(key)) info.group=Group::include;
        else if (misc.contains(key)) info.group=Group::misc;
        else if (asset!="-" && remove.contains(asset)) info.group=Group::exclude;
        else if (asset!="-" && add.contains(asset)) info.group=Group::include;
        objects.emplace(id,std::move(info));
    }
}

template<class T> static T provider(const char* name) {
    auto mod=GetModuleHandleW(L"lugraphics.dll");
    auto fn=mod ? GetProcAddress(mod,name) : nullptr;
    T visit;
    static_assert(sizeof visit==sizeof fn);
    memcpy(&visit,&fn,sizeof fn);
    return visit;
}

lot::VisitTransforms transformProvider() {
    return provider<lot::VisitTransforms>("VisitLotTransforms");
}

lot::VisitLights lightProvider() {
    return provider<lot::VisitLights>("VisitLotLights");
}

lot::VisitMailbox mailboxProvider() {
    return provider<lot::VisitMailbox>("VisitMailboxVisibility");
}

void suspendCompanion(bool pause) {
    if (auto notify=provider<void (__cdecl*)(int)>("SuspendGraphicsProbe")) notify(pause);
}

int frontendActive() {
    auto query=provider<int (__cdecl*)()>("LotFrontendActive");
    return query ? query() : -1;
}

// Build the index from the current replay. The probe callback only compares
// identities and updates existing slots. No COM calls or allocations in it.
void resolveOwners(GeometryReplay& frame) {
    auto catalog=frame.catalog;
    if (!catalog || catalog->objects.empty()) return;
    auto paths=catalog->meshes.empty() ? nullptr : provider<lot::VisitPaths>("VisitLotHierarchy");
    if (paths) matchOwners(frame,nullptr,paths);
    else if (auto visit=provider<lot::Visit>("VisitLotOwners")) matchOwners(frame,visit);
}

void matchOwners(GeometryReplay& frame,lot::Visit visit,lot::VisitPaths paths) {
    auto& keys=frame.bindings;
    keys.clear();
    for (size_t i=0;i<frame.states.size();++i) {
        auto& s=frame.states[i];
        if (!s.cutout) keys.emplace_back(BufferKey{uintptr_t(s.vb.get()),uintptr_t(s.ib.get()),
            frame.draws[i].vertex_count,s.stride},i);
    }
    if (keys.empty()) return;
    std::sort(keys.begin(),keys.end());
    lot::Stats stats{};
    static constexpr auto collect=[](void* context,const lot::Binding& binding,const lot::Node* leaf) {
        auto& f=*static_cast<GeometryReplay*>(context);
        BufferKey key{uintptr_t(binding.vb),uintptr_t(binding.ib),binding.vertices,binding.stride};
        auto& entries=f.bindings;
        auto it=std::lower_bound(entries.begin(),entries.end(),key,
            [](const auto& entry,BufferKey k){return entry.first<k;});
        if (it==entries.end() || it->first!=key) return;
        const auto& db=f.catalog->objects;
        auto obj=db.find(binding.lot);
        auto& owners=f.states[it->second].owners;
        if (obj==db.end()) { owners.conflict=true; return; }
        auto group=obj->second.group;
        if (leaf && group!=Group::include && group!=Group::exclude && group!=Group::misc) {
            const auto& rules=f.catalog->meshes;
            auto rule=rules.find(binding.lot);
            if (rule!=rules.end()) {
                for (auto node=leaf;node && group!=Group::misc;node=node->parent) {
                    if (!node->name) continue;
                    for (const auto& name:rule->second) if (!_stricmp(node->name,name.c_str())) {
                        group=Group::misc;
                        owners.mesh=true;
                        break;
                    }
                }
            }
        }
        owners.add(binding.lot,group);
    };
    auto plain=[](void* c,const lot::Binding& b){ collect(c,b,nullptr); };
    bool failed=(paths ? paths(&frame,collect,&stats) : visit(&frame,plain,&stats))!=0 || stats.faults;
    Owners shared;
    BufferKey previous{};
    for (auto [key,i]:keys) {
        auto& state=frame.states[i];
        if (key!=previous) { shared=state.owners; previous=key; }
        state.owners=failed ? Owners{} : shared;
        if (failed || !shared.first) continue;
        if (shared.conflict) {
            // A shared buffer cannot safely distinguish a selected branch from its sibling.
            if (shared.mesh) { state.group=Group::exclude; state.rule="ambiguous mesh"; }
            continue;
        }
        state.group=shared.group;
        state.rule=shared.mesh ? "live mesh" : "live LOT";
    }
    keys.clear();
}

unsigned readId(IDirect3DDevice9* d,IDirect3DSurface9* color,POINT pt) {
    auto a=d->lpVtbl;
    D3DSURFACE_DESC desc{};
    if (FAILED(color->lpVtbl->GetDesc(color,&desc))) return 0;
    IDirect3DSurface9* raw=nullptr;
    Com<IDirect3DSurface9> resolved;
    if (desc.MultiSampleType!=D3DMULTISAMPLE_NONE) {
        if (FAILED(a->CreateRenderTarget(d,desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&raw,nullptr))) return 0;
        resolved.reset(raw);
        if (FAILED(a->StretchRect(d,color,nullptr,raw,nullptr,D3DTEXF_NONE))) return 0;
        color=resolved.get();
    }
    RECT src{pt.x,pt.y,pt.x+1,pt.y+1};
    if (FAILED(a->CreateRenderTarget(d,1,1,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&raw,nullptr))) return 0;
    Com<IDirect3DSurface9> pixel(raw);
    if (FAILED(a->StretchRect(d,color,&src,raw,nullptr,D3DTEXF_NONE)) ||
        FAILED(a->CreateOffscreenPlainSurface(d,1,1,desc.Format,D3DPOOL_SYSTEMMEM,&raw,nullptr))) return 0;
    Com<IDirect3DSurface9> cpu(raw);
    D3DLOCKED_RECT lock{};
    if (FAILED(a->GetRenderTargetData(d,pixel.get(),raw)) ||
        FAILED(raw->lpVtbl->LockRect(raw,&lock,nullptr,D3DLOCK_READONLY))) return 0;
    unsigned rgb=*static_cast<const DWORD*>(lock.pBits);
    raw->lpVtbl->UnlockRect(raw);
    // Reject mixed MSAA edge samples.
    unsigned id=rgb&65535;
    return ((rgb>>16)&255)==pickCheck(id) ? id : 0;
}

// Only picks need a printable path. Never retain game strings across callbacks.
static std::string describeMesh(BufferKey key,int id) {
    auto visit=provider<lot::VisitPaths>("VisitLotHierarchy");
    if (!visit) return {};
    struct Pick { BufferKey key; int id; char path[1024]{}; bool ambiguous=false; } pick{key,id};
    auto describe=[](void* context,const lot::Binding& b,const lot::Node* leaf) {
        auto& p=*static_cast<Pick*>(context);
        if (p.id!=b.lot || p.key!=BufferKey{uintptr_t(b.vb),uintptr_t(b.ib),b.vertices,b.stride}) return;
        char path[1024]{};
        size_t used=0;
        const char* target=nullptr;
        bool lod=false;
        for (auto n=leaf;n;n=n->parent) {
            if (!n->name || !*n->name) continue;
            if (!target || (n->lod && !lod)) target=n->name;
            lod|=n->lod;
            int count=snprintf(path+used,sizeof path-used,"%s%s%s",used ? " <- " : " | mesh ",
                n->lod ? "[LOD] " : "",n->name);
            if (count<0 || size_t(count)>=sizeof path-used) {p.ambiguous=true; return;}
            used+=count;
        }
        if (!target) {p.ambiguous=true; return;}
        if (!strpbrk(target,"=/\\\n\r")) {
            int count=snprintf(path+used,sizeof path-used," | %d/%s=true | Target=%d/%s",p.id,target,p.id,target);
            if (count<0 || size_t(count)>=sizeof path-used) {p.ambiguous=true; return;}
        }
        if (*p.path && strcmp(path,p.path)) p.ambiguous=true;
        else strcpy_s(p.path,path);
    };
    lot::Stats stats{};
    if (visit(&pick,describe,&stats) || stats.faults) return " | hierarchy unavailable";
    if (pick.ambiguous) return " | no unique named mesh";
    return pick.path;
}

void inspectPixel(GeometryReplay& frame,IDirect3DDevice9* d,IDirect3DSurface9* color,POINT pt,const LightCatalog* lights) {
    auto catalog=frame.catalog;
    if (!catalog) return;
    auto id=readId(d,color,pt);
    std::string result="No clear draw. Try the interior of an opaque surface.";
    if (id && id<=frame.states.size()) {
        auto& s=frame.states[id-1];
        auto& draw=frame.draws[id-1];
        auto& o=s.owners;
        result=std::string(s.selected ? "CAST" : "NO CAST")+" | "+groupNames[unsigned(s.group)]+" | "+s.rule;
        if (o.conflict) result+=" (shared or unknown ownership)";
        if (!o.first) result+=" | LOT unknown";
        for (int n:{o.first,o.second}) if (n) {
            auto& info=catalog->objects.at(n);
            result+=" | LOT "+std::to_string(n)+" "+info.name+" | "+info.asset;
            if (lights) result+=lights->describe(n);
        }
        if (o.more) result+=" | more owners";
        if (o.first && !o.second && !o.conflict)
            result+=describeMesh({uintptr_t(s.vb.get()),uintptr_t(s.ib.get()),draw.vertex_count,s.stride},o.first);
        result+=" | vertices "+std::to_string(draw.vertex_count)+" triangles "+std::to_string(draw.primitives);
    }
    FILE* out=nullptr;
    std::error_code error;
    std::filesystem::create_directory(std::filesystem::path(catalog->report).parent_path(),error);
    if (!_wfopen_s(&out,catalog->report.c_str(),L"ab")) {
        fprintf(out,"%s\n",result.c_str());
        fclose(out);
    }
    D3DDEVICE_CREATION_PARAMETERS params{};
    if (SUCCEEDED(d->lpVtbl->GetCreationParameters(d,&params))) {
        wchar_t text[1024]{};
        if (MultiByteToWideChar(CP_UTF8,0,result.c_str(),-1,text,1024)) SetWindowTextW(params.hFocusWindow,text);
    }
}
}
