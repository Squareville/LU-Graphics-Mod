#pragma once
#include <cstdint>

namespace lot {
// Synchronous, valid only during the callback. Resource pointers never leave the process.
struct Binding {
    uint64_t object;
    int lot;
    unsigned vertices;
    const void* vb;
    const void* ib;
    unsigned stride;
    uint64_t hash;
};
struct Transform { float rotation[3][3], position[3], scale; };
// Return false at the root to skip descendants of unrelated LOTs.
using TransformReport=bool (__cdecl*)(void*,uint64_t,int,const char*,bool,const Transform&);
using VisitTransforms=int (__cdecl*)(void*,TransformReport,struct Stats*);
// Report playing emitters after transforms. Zero is an active emission gap.
// Omit inactive emitters so light history is discarded immediately.
using EmitterReport=void (__cdecl*)(void*,uint64_t,const char*,float);
using VisitLights=int (__cdecl*)(void*,TransformReport,Stats*,EmitterReport);
struct Stats {
    unsigned objects,roots,meshes,data,streams,faults;
};
// Stack-backed chain ending at the render root. Copy names before returning.
struct Node {
    const Node* parent;
    const char* name;
    bool lod;
};
using PathReport=void (__cdecl*)(void*,const Binding&,const Node*);
using VisitPaths=int (__cdecl*)(void*,PathReport,Stats*);
using Report=void (__cdecl*)(void*,const Binding&);
using Visit=int (__cdecl*)(void*,Report,Stats*);
}
