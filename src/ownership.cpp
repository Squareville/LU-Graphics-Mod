#include "gtao.h"
#include <cstdio>
#include <fstream>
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
    report=dir+L"LU-Inspect.txt";
    auto misc=readKeys(ini,L"MiscLOT");
    auto include=readKeys(ini,L"IncludeLOT"),exclude=readKeys(ini,L"ExcludeLOT");
    auto add=readKeys(ini,L"IncludeAsset"),remove=readKeys(ini,L"ExcludeAsset");
    std::ifstream input((dir+L"LU-Objects.tsv").c_str());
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

// Build the index from the current replay. The probe callback only compares
// identities and updates existing slots. No COM calls or allocations in it.
void resolveOwners(Gtao& frame) {
    auto catalog=frame.shadowSettings.catalog;
    if (!catalog || catalog->objects.empty()) return;
    auto mod=GetModuleHandleW(L"LotProbe.dll");
    if (!mod) return;
    auto fn=GetProcAddress(mod,"VisitLotOwners");
    if (!fn) return;
    lot::Visit visit;
    static_assert(sizeof visit==sizeof fn);
    memcpy(&visit,&fn,sizeof fn);
    matchOwners(frame,visit);
}

void matchOwners(Gtao& frame,lot::Visit visit) {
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
    auto collect=[](void* context,const lot::Binding& binding) {
        auto& f=*static_cast<Gtao*>(context);
        BufferKey key{uintptr_t(binding.vb),uintptr_t(binding.ib),binding.vertices,binding.stride};
        auto& entries=f.bindings;
        auto it=std::lower_bound(entries.begin(),entries.end(),key,
            [](const auto& entry,BufferKey k){return entry.first<k;});
        if (it==entries.end() || it->first!=key) return;
        const auto& db=f.shadowSettings.catalog->objects;
        auto obj=db.find(binding.lot);
        auto& owners=f.states[it->second].owners;
        if (obj==db.end()) owners.conflict=true;
        else owners.add(binding.lot,obj->second.group);
    };
    bool failed=visit(&frame,collect,&stats)!=0 || stats.faults;
    Owners shared;
    BufferKey previous{};
    for (auto [key,i]:keys) {
        auto& state=frame.states[i];
        if (key!=previous) { shared=state.owners; previous=key; }
        state.owners=failed ? Owners{} : shared;
        if (failed || !shared.first || shared.conflict) continue;
        state.group=shared.group;
        state.rule="live LOT";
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

void inspectPixel(Gtao& frame,IDirect3DDevice9* d,IDirect3DSurface9* color,POINT pt) {
    auto catalog=frame.shadowSettings.catalog;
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
        }
        if (o.more) result+=" | more owners";
        result+=" | vertices "+std::to_string(draw.vertex_count)+" triangles "+std::to_string(draw.primitives);
    }
    FILE* out=nullptr;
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
