#pragma once
#include "bindings.h"
#include <cmath>

namespace lot {
struct Range {
    unsigned type{};
    int base{};
    unsigned minVertex{},vertices{},start{},primitives{},offset{},stride{};
    bool operator==(const Range&) const = default;
};
struct Properties {
    int alpha=-1,reference=-1,z=-1;
    float material=-1;
};
struct Opacity {
    Properties local{},resolved{};
    float fade=-1,brick=-1;
    bool valid=false,state=false;
};
enum class Pass { unknown,opaque,test,blend };
inline Pass predict(const Opacity& o,bool brickVariant=false) {
    // LU 1.10.64 common classifier 0109F5A0 and brick variant 010A5DF0.
    if (!o.valid) return Pass::unknown;
    auto translucent=[](float a){ return a>=0 && a<0.99999f; };
    if (translucent(o.fade)) return Pass::blend;
    if (o.local.alpha>=0 && (o.local.alpha&0x200)) return Pass::test;
    if (translucent(o.local.material) || (brickVariant && translucent(o.brick))) return Pass::blend;
    return Pass::opaque;
}
inline Pass observed(int blend,int test,int write,int depth) {
    if (blend<0 || test<0 || write<0 || depth<0 || (blend && test)) return Pass::unknown;
    if (blend) return Pass::blend;
    if (test) return Pass::test;
    return write && depth ? Pass::opaque : Pass::unknown;
}
struct RigidSample {
    Opacity opacity{};
    Visibility visibility{};
    Range range{};
    unsigned total{},streams{},ranges{},part{},indexBytes{};
    bool skin{},blocked{};
    const char* status="missing";
};
using Filter=bool (__cdecl*)(void*,int);
using RigidReport=void (__cdecl*)(void*,const RigidSample&);
using VisitRigid=int (__cdecl*)(void*,Filter,RigidReport,Stats*);

// Validate all strips before reporting any. Never dereference the graphics
// interfaces here. The callback gets only the current range, not the array.
inline const char* validateRanges(const RigidSample& s,const uint16_t* lengths) {
    const auto& r=s.range;
    if (s.skin) return "skin";
    if (!s.visibility.mesh.vb || !s.visibility.mesh.ib) return "unbuffered";
    if (s.streams!=1 || r.stride<12) return "layout";
    if (!r.vertices || r.vertices!=s.total) return "partial";
    if (!r.primitives || !s.ranges || s.ranges>65535 || (r.type!=4 && r.type!=5)) return "topology";
    if (lengths && r.type!=5) return "topology";
    if (!lengths && s.ranges!=1) return "missingLengths";
    uint64_t indices=r.type==4 ? 3ull*r.primitives : uint64_t(r.primitives)+2ull*s.ranges;
    if (indices>s.indexBytes/2) return "indexSize";
    if (lengths) {
        uint64_t sum=0;
        for (unsigned i=0;i<s.ranges;++i) {
            if (lengths[i]<3) return "shortStrip";
            sum+=lengths[i];
        }
        if (sum!=indices) return "stripSum";
    }
    return "ok";
}
inline void ranges(void* ctx,RigidReport report,RigidSample& s,const uint16_t* lengths) {
    s.status=validateRanges(s,lengths);
    if (s.status[0]!='o' || !lengths) { report(ctx,s); return; }
    for (s.part=0;s.part<s.ranges;++s.part) {
        s.range.primitives=lengths[s.part]-2u;
        report(ctx,s);
        s.range.start+=lengths[s.part];
    }
}
}
