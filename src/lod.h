#pragma once
#include <cstddef>
#include <cstring>

namespace lu::lod {
void setDistance(unsigned percent);

// Client 1.10.64 range selection reads only the camera's world transform
// and distance skew. Never alter the real camera, even temporarily.
struct Camera {
    std::byte prefix[0x120];
    float skew;
};
static_assert(offsetof(Camera,skew)==0x120);

// x86 thiscall passes the range data in ECX and both arguments on the stack.
// An unused EDX parameter gives the wrapper the same layout.
using Select = int (__fastcall*)(void*,void*,const Camera*,const void*);

inline int select(Select original,void* ranges,const Camera* camera,const void* node,float scale) {
    if (scale==1.f) return original(ranges,nullptr,camera,node);
    Camera local;
    std::memcpy(&local,camera,sizeof local);
    local.skew*=scale;
    return original(ranges,nullptr,&local,node);
}
} // namespace lu::lod
