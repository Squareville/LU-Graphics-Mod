#pragma once
#include "msaa.h"
#include <array>
#include <cmath>
#include <algorithm>
#include <numbers>
#include <optional>
#include <map>
#include <memory>
#include <string>
#include <cstdio>
#include "../shared/mod_paths.h"

namespace lu::probe {
constexpr unsigned size=128, levels=8;
using Face=std::array<DWORD,size*size>;
using Cube=std::array<Face,6>;
// Only diagnostic captures go to disk. Keep the section name from probes.ini.
inline bool writeFace(const std::wstring& directory,const std::wstring& section,
                      const wchar_t* face,const Face& pixels) {
    auto path=directory+section+L"-"+face+L".bmp";
    if (path.size()>=MAX_PATH || section.find_first_of(L"<>:\"/\\|?*")!=std::wstring::npos ||
        std::any_of(section.begin(),section.end(),[](wchar_t c){return c<32;})) return false;
    FILE* out=nullptr;
    if (_wfopen_s(&out,path.c_str(),L"wb")) return false;
    BITMAPFILEHEADER header{0x4d42,54+sizeof pixels,0,0,54};
    BITMAPINFOHEADER info{40,128,-128,1,32,BI_RGB,sizeof pixels};
    bool ok=fwrite(&header,sizeof header,1,out) && fwrite(&info,sizeof info,1,out) && fwrite(pixels.data(),sizeof pixels,1,out);
    return fclose(out)==0 && ok;
}

// Compare the unfiltered RGB readback, before hemisphere attenuation.
struct FaceStats {
    uint64_t hash=14695981039346656037ull;
    unsigned black=0;
    double mean=0;
    explicit FaceStats(const Face& pixels) {
        uint64_t sum=0;
        for (DWORD pixel:pixels) {
            const unsigned rgb=pixel&0xffffffu;
            hash=(hash^rgb)*1099511628211ull;
            black+=rgb==0;
            sum+=2126*((rgb>>16)&255)+7152*((rgb>>8)&255)+722*(rgb&255);
        }
        mean=double(sum)/(10000.0*pixels.size());
    }
};
inline std::wstring historyName(unsigned sequence) {
    return L"probe-history-"+std::to_wstring(sequence%12);
}

struct Streaming {
    int eventScene=-1, bound=-1, terrain=-1, pending=-1, active=-1;
    unsigned mask=0;
    ULONGLONG sampled=0;
    bool fault=false;
    int loaded() const { return pending<0 ? -1 : int(pending==0); }
};

struct Scene {
    int world=-1;
    char group[64]{};
    float blend=1;
    int overrideScene=-1;
    Streaming stream{};
    std::wstring section() const {
        if (world<0) return L"FrontEnd";
        auto key=std::to_wstring(world);
        if (overrideScene>=0) return key+L".Scene"+std::to_wstring(overrideScene);
        if (*group) {
            key+=L'.';
            key.append(group,group+strlen(group));
        }
        return key;
    }
};

using Position=std::array<float,3>;
inline std::optional<Position> parsePosition(const wchar_t* text) {
    Position p{};
    wchar_t trailing;
    if (swscanf_s(text,L" %f , %f , %f %lc",&p[0],&p[1],&p[2],&trailing,1u)!=3 ||
        !std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return {};
    return p;
}
inline std::optional<Position> position(const wchar_t* section) {
    wchar_t path[MAX_PATH],value[128]{};
    auto name=settingsPath(path);
    if (!name || wcscpy_s(name,MAX_PATH-(name-path),L"probes.ini")) return {};
    if (GetPrivateProfileStringW(section,L"Position",L"",value,128,path)>=127) return {};
    return parsePosition(value);
}

// One managed cube per visited environment, owned by the render thread.
struct Cache {
    int world=-1;
    std::map<std::wstring,Com<IDirect3DCubeTexture9>> cubes;
    IDirect3DCubeTexture9 *current=nullptr,*previous=nullptr;
    float blend=1;
    std::wstring selected;
    std::optional<Position> origin;
    void setOrigin(std::optional<Position> value) {
        origin=value;
        if (!origin) {
            current=previous=nullptr;
            blend=1;
            cubes.erase(selected);
        }
    }
    void select(const Scene& scene) {
        if (scene.world!=world) {
            *this={};
            world=scene.world;
        }
        auto key=scene.section();
        if (key!=selected) {
            previous=current;
            selected=key;
            auto it=cubes.find(key);
            current=it==cubes.end() ? nullptr : it->second.get();
        }
        blend=previous ? scene.blend : 1;
        if (blend>=1) previous=nullptr;
    }
    void publish(Com<IDirect3DCubeTexture9> cube) {
        if (previous==current) previous=nullptr;
        cubes[selected]=std::move(cube);
        current=cubes[selected].get();
    }
};
inline thread_local Cache cache;
inline thread_local bool visible=false;


struct Vec {
    float x,y,z;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator*(float s) const { return {x*s,y*s,z*s}; }
};
inline Vec cross(Vec a,Vec b) {
    return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
inline Vec unit(Vec a) { return a*(1/std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z)); }
inline Vec direction(unsigned face,float u,float v) {
    switch (face) {
    case 0:return {1,-v,-u};
    case 1:return {-1,-v,u};
    case 2:return {u,1,v};
    case 3:return {u,-1,-v};
    case 4:return {u,-v,1};
    default:return {-u,-v,-1};
    }
}
// Select a face per sample so wide lobes gather across edges.
inline DWORD sample(const Cube& cube,Vec d) {
    float x=std::abs(d.x),y=std::abs(d.y),z=std::abs(d.z);
    unsigned f;
    float u,v;
    if (x>=y && x>=z) {
        f=d.x>0 ? 0 : 1; u=-d.z/d.x; v=-d.y/x;
    } else if (y>=z) {
        f=d.y>0 ? 2 : 3; u=d.x/y; v=d.z/d.y;
    } else {
        f=d.z>0 ? 4 : 5; u=d.x/d.z; v=-d.y/z;
    }
    auto index=[](float t){return std::clamp(int((1+t)*(size/2)),0,int(size)-1);};
    return cube[f][index(v)*size+index(u)];
}

// Smoothly fade linear radiance to zero 20 degrees below the horizon.
inline float hemisphereGain(float y) {
    constexpr float cutoff=0.34202014f; // sin(20 degrees)
    float t=std::clamp(-y/cutoff,0.f,1.f);
    return 1.f-t*t*(3.f-2.f*t);
}
inline void shadeLowerHemisphere(Cube& cube) {
    for (unsigned f=0;f<cube.size();++f)
        for (unsigned y=0;y<size;++y)
            for (unsigned x=0;x<size;++x) {
                auto d=direction(f,(2*x+1.f)/size-1,(2*y+1.f)/size-1);
                if (d.y>=0) continue;
                // The capture uses gamma 2. Scale encoded RGB by sqrt(gain).
                float scale=std::sqrt(hemisphereGain(unit(d).y));
                auto& c=cube[f][y*size+x];
                auto channel=[&](unsigned shift){return DWORD(((c>>shift)&255)*scale+.5f)<<shift;};
                c=(c&0xff000000u)|channel(16)|channel(8)|channel(0);
            }
}

// GGX importance sampling for the split-sum approximation (view = normal).
// Filter in linear light using a gamma-2 approximation for LU's LDR captures.
struct Kernel {
    Vec samples[1024];
    unsigned count=0;
    float weight=0;
    explicit Kernel(unsigned mip) {
        float r=float(mip)/(levels-1), a=r*r;
        unsigned total=std::min(1024u,64u<<mip);
        for (unsigned i=0;i<total;++i) {
            float v=0,bit=.5f;
            for (unsigned j=i;j;j>>=1,bit*=.5f) if (j&1) v+=bit;
            float z=2*(1-v)/(1+(a*a-1)*v)-1;
            if (z<=0) continue;
            float phi=2*std::numbers::pi_v<float>*i/total;
            float w=std::sqrt(std::max(0.f,1-z*z));
            samples[count++]={w*std::cos(phi),w*std::sin(phi),z};
            weight+=z;
        }
    }
    DWORD filter(const Cube& cube,Vec n) const {
        Vec t=unit(cross(std::abs(n.y)<.99f ? Vec{0,1,0} : Vec{1,0,0},n));
        Vec b=cross(n,t),sum{};
        for (unsigned i=0;i<count;++i) {
            auto s=samples[i];
            DWORD c=sample(cube,t*s.x+b*s.y+n*s.z);
            float r=float((c>>16)&255),g=float((c>>8)&255),blue=float(c&255);
            sum=sum+Vec{r*r,g*g,blue*blue}*s.z;
        }
        auto encode=[&](float c){return DWORD(std::sqrt(c/weight)+.5f);};
        return 0xff000000u|(encode(sum.x)<<16)|(encode(sum.y)<<8)|encode(sum.z);
    }
};
inline bool upload(IDirect3DDevice9* d,const Cube& capture,Com<IDirect3DCubeTexture9>& output) {
    IDirect3DCubeTexture9* raw=nullptr;
    if (FAILED(d->lpVtbl->CreateCubeTexture(d,size,levels,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&raw,nullptr))) return false;
    Com<IDirect3DCubeTexture9> next(raw);
    // Keep diagnostic BMPs raw. Filter every mip from the same shaded source.
    std::unique_ptr<Cube> shaded(new(std::nothrow) Cube(capture));
    if (!shaded) return false;
    shadeLowerHemisphere(*shaded);
    const auto& source=*shaded;
    for (unsigned mip=0;mip<levels;++mip) {
        const unsigned width=size>>mip;
        Kernel kernel(mip);
        for (unsigned i=0;i<6;++i) {
            auto f=D3DCUBEMAP_FACES(i);
            D3DLOCKED_RECT lock{};
            if (FAILED(raw->lpVtbl->LockRect(raw,f,mip,&lock,nullptr,0))) return false;
            for (unsigned y=0;y<width;++y) {
                auto row=reinterpret_cast<DWORD*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch);
                for (unsigned x=0;x<width;++x) {
                    row[x]=mip ? kernel.filter(source,unit(direction(i,(2*x+1.f)/width-1,(2*y+1.f)/width-1)))
                               : source[i][y*size+x];
                }
            }
            if (FAILED(raw->lpVtbl->UnlockRect(raw,f,mip))) return false;
        }
    }
    output=std::move(next);
    return true;
}
} // namespace lu::probe
