#pragma once
#include <cstdint>
#include <cstring>
namespace lot {
constexpr unsigned samples=16;
// Ordered object-space XYZ only. Ignore float sign on zero.
inline uint64_t fingerprint(const void* data,unsigned count,unsigned stride) {
    uint64_t h=14695981039346656037ull;
    for (unsigned i=0;i<count && i<samples;++i) {
        uint32_t xyz[3];
        std::memcpy(xyz,static_cast<const unsigned char*>(data)+i*stride,sizeof xyz);
        for (auto bits:xyz) h=(h^((bits<<1)==0 ? 0u : bits))*1099511628211ull;
    }
    return h;
}
}
