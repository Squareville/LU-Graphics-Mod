#pragma once
#include "casters.h"
#include "../shared/bindings.h"
#include <string>
#include <compare>
#include <unordered_map>

namespace lu {
struct LotInfo {
    Group group=Group::other;
    std::string name, asset;
};
struct Catalog {
    std::unordered_map<int,LotInfo> objects;
    std::unordered_map<int,std::vector<std::string>> meshes;
    std::wstring report;
    void load(const wchar_t* ini);
};
struct BufferKey {
    uintptr_t vb,ib;
    unsigned vertices,stride;
    auto operator<=>(const BufferKey&) const = default;
};
struct Owners {
    int first=0,second=0;
    Group group=Group::other;
    bool conflict=false,more=false,mesh=false;
    void add(int id,Group kind) {
        if (!first) {first=id; group=kind; return;}
        conflict |= kind!=group;
        if (id==first || id==second) return;
        if (!second) second=id;
        else more=true;
    }
};
inline unsigned pickCheck(unsigned id) { return ((id*197u)^(id>>8)^0xadu)&255; }
struct GeometryReplay;
struct LightCatalog;
lot::VisitMailbox mailboxProvider();
void suspendCompanion(bool pause);
int frontendActive();
void resolveOwners(GeometryReplay&);
void matchOwners(GeometryReplay&,lot::Visit,lot::VisitPaths=nullptr);
unsigned readId(IDirect3DDevice9*,IDirect3DSurface9*,POINT);
void inspectPixel(GeometryReplay&,IDirect3DDevice9*,IDirect3DSurface9*,POINT,const LightCatalog*);
}
