#pragma once
#include "msaa.h"
#include <bit>
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include <cstring>
#include <string>

using lu::Com;

namespace fixture {
inline void check(HRESULT status, const char* operation) {
    if (FAILED(status)) { std::fprintf(stderr, "%s: %08lX\n", operation, static_cast<unsigned long>(status)); std::exit(1); }
}
inline void require(bool value, const char* operation) {
    if (!value) { std::fprintf(stderr, "%s\n", operation); std::exit(1); }
}

void reconstructionTest(IDirect3DDevice9* d);
void spatialTest(IDirect3DDevice9* d);
void bokehTest(IDirect3DDevice9*,const wchar_t*,int);
void cameraTest(IDirect3DDevice9* d,const wchar_t* mode,int scale);
void traceTest(IDirect3DDevice9* d);
void blendLayer(IDirect3DDevice9* d,UINT width,UINT height,DWORD rgba,bool additive=false,
                IDirect3DPixelShader9* sky=nullptr);
void shadow_test(IDirect3DDevice9* d,const wchar_t* world,const wchar_t* item,const wchar_t* circle,int view,bool bench,int samples,bool dense);
void materialTest(IDirect3DDevice9* d, const wchar_t* path, bool enabled, bool debug, const wchar_t* basic, bool ao, int mask, int bench, bool gameplay);
void frame(IDirect3DDevice9* device, unsigned samples, unsigned generation, unsigned index);
void negative_controls(IDirect3DDevice9* device);
} // namespace fixture
