#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace lu::probe::dds {
// One portable, opaque, legacy DDS layout. No DX10 extension or row padding.
constexpr unsigned edge=128, mipCount=8;
constexpr unsigned blocks(unsigned mip) { return ((edge>>mip)+3)/4; }
constexpr unsigned length(unsigned mip) { return 8*blocks(mip)*blocks(mip); }
constexpr unsigned faceBytes=[] {
    unsigned n=0;
    for (unsigned level=0;level<mipCount;++level) n+=length(level);
    return n;
}();
constexpr std::array<uint32_t,32> header=[] {
    std::array<uint32_t,32> h{};
    h[0]=0x20534444; h[1]=124; h[2]=0xa1007; // CAPS, WIDTH, HEIGHT, PIXELFORMAT, MIPMAPCOUNT, LINEARSIZE
    h[3]=h[4]=edge; h[5]=length(0); h[7]=mipCount;
    h[19]=32; h[20]=4; h[21]=0x31545844; // FOURCC DXT1
    h[27]=0x401008; h[28]=0xfe00; // complex, texture, mipmapped, all six faces
    return h;
}();
constexpr unsigned fileBytes=sizeof(header)+6*faceBytes;
static_assert(fileBytes==65744);
inline bool valid(const void* data,size_t bytes) {
    return bytes==fileBytes && data && !std::memcmp(data,header.data(),sizeof header);
}
}
