#pragma once
#include "probe_cube.h"
#include "probe_dds.h"

namespace lu::probe {
static_assert(size==dds::edge && levels==dds::mipCount);
using Packed=std::array<BYTE,dds::fileBytes>;
inline bool loadFile(const wchar_t* path,Packed& bytes) {
    FILE* input=nullptr;
    if (_wfopen_s(&input,path,L"rb")) return false;
    bool ok=fread(bytes.data(),1,bytes.size(),input)==bytes.size() && fgetc(input)==EOF &&
            !ferror(input) && dds::valid(bytes.data(),bytes.size());
    fclose(input);
    return ok;
}

inline bool uploadPacked(IDirect3DDevice9* device,const Packed& bytes,Com<IDirect3DCubeTexture9>& result) {
    if (!dds::valid(bytes.data(),bytes.size())) return false;
    IDirect3DCubeTexture9* raw=nullptr;
    if (FAILED(device->lpVtbl->CreateCubeTexture(device,size,levels,0,D3DFMT_DXT1,D3DPOOL_MANAGED,&raw,nullptr))) return false;
    Com<IDirect3DCubeTexture9> cube(raw);
    auto data=bytes.data()+sizeof(dds::header);
    for (unsigned face=0;face<6;++face) for (unsigned mip=0;mip<levels;++mip) {
        auto f=D3DCUBEMAP_FACES(face);
        D3DLOCKED_RECT lock{};
        if (FAILED(raw->lpVtbl->LockRect(raw,f,mip,&lock,nullptr,0))) return false;
        const auto pitch=dds::blocks(mip)*8;
        bool valid=lock.pBits && lock.Pitch>=int(pitch);
        if (valid) for (unsigned row=0;row<dds::blocks(mip);++row) {
            memcpy(static_cast<BYTE*>(lock.pBits)+row*lock.Pitch,data,pitch);
            data+=pitch;
        }
        if (FAILED(raw->lpVtbl->UnlockRect(raw,f,mip)) || !valid) return false;
    }
    result=std::move(cube);
    return true;
}

inline bool loadPack(IDirect3DDevice9* d,const std::wstring& key,Com<IDirect3DCubeTexture9>& result) {
    if (key.empty() || key.find_first_of(L"<>:\"/\\|?*")!=key.npos ||
        std::any_of(key.begin(),key.end(),[](wchar_t c){return c<32;})) return false;
    wchar_t path[MAX_PATH];
    auto name=settingsPath(path);
    if (!name) return false;
    *name=0;
    auto data=std::make_unique<Packed>();
    for (auto folder:{L"probes\\local\\",L"probes\\"}) {
        auto file=std::wstring(path)+folder+key+L".dds";
        if (loadFile(file.c_str(),*data) && uploadPacked(d,*data,result)) return true;
    }
    return false;
}

inline void selectPacked(IDirect3DDevice9* d,const Scene& scene) {
    cache.select(scene);
    if (scene.world<0 || cache.current || cache.cubes.contains(cache.selected)) return;
    if (d->lpVtbl->TestCooperativeLevel(d)!=D3D_OK) return;
    // Cache misses for the world visit, including unauthored sections.
    Com<IDirect3DCubeTexture9> cube;
    if (position(cache.selected.c_str())) loadPack(d,cache.selected,cube);
    cache.publish(std::move(cube));
}
}
