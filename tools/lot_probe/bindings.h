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
struct Stats {
    unsigned objects,roots,meshes,data,streams,faults;
};
using Report=void (__cdecl*)(void*,const Binding&);
using Visit=int (__cdecl*)(void*,Report,Stats*);
}
