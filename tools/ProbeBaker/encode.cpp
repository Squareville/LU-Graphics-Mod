// Standalone offline encoder. Same cube convention and GGX response as LU Graphics.
#include "../../src/probe_cube.h"
#include "../../src/probe_dds.h"
#include <filesystem>
#include <fstream>
#include <vector>
#include <iostream>

namespace {
using namespace lu::probe;
using RGB=std::array<int,3>;
RGB rgb(DWORD x) { return {int(x>>16&255),int(x>>8&255),int(x&255)}; }
unsigned pack(RGB c) {
    return ((c[0]*31+127)/255<<11)|((c[1]*63+127)/255<<5)|((c[2]*31+127)/255);
}
RGB unpack(unsigned c) {
    int r=c>>11,g=(c>>5)&63,b=c&31;
    return {r*8+(r>>2),g*4+(g>>4),b*8+(b>>2)};
}
int distance(RGB a,RGB b) {
    int r=a[0]-b[0],g=a[1]-b[1],blue=a[2]-b[2];
    return r*r+g*g+blue*blue;
}
struct Block {
    std::array<RGB,16> pixels;
    unsigned a=0,b=0,indices=0;
    int error=INT_MAX;
    void fit(unsigned x,unsigned y) {
        if (x<y) std::swap(x,y);
        if (x==y) { if (x<65535) ++x; else --y; }
        RGB palette[4]={unpack(x),unpack(y)};
        for (int k=0;k<3;++k) {
            palette[2][k]=(2*palette[0][k]+palette[1][k])/3;
            palette[3][k]=(palette[0][k]+2*palette[1][k])/3;
        }
        unsigned codes=0;
        int sum=0;
        for (int i=0;i<16;++i) {
            int score=INT_MAX,code=0;
            for (int j=0;j<4;++j) {
                int d=distance(pixels[i],palette[j]);
                if (d<score) {score=d; code=j;}
            }
            sum+=score;
            if (sum>=error) return;
            codes|=unsigned(code)<<(2*i);
        }
        a=x; b=y; indices=codes; error=sum;
    }
    uint64_t encode() {
        // Start with the most distant colors, then refit the two endpoints
        // to all sixteen assignments by least squares in encoded RGB.
        int span=-1;
        RGB low{},high{};
        for (int i=0;i<16;++i) for (int j=0;j<i;++j) {
            int d=distance(pixels[i],pixels[j]);
            if (d>span) {span=d; low=pixels[i]; high=pixels[j];}
        }
        fit(pack(low),pack(high));
        for (int iteration=0;iteration<8 && error;++iteration) {
            int aa=0,bb=0,ab=0;
            RGB u{},v{};
            for (int i=0;i<16;++i) {
                constexpr int weights[]={3,0,2,1};
                int s=weights[(indices>>(2*i))&3],t=3-s;
                aa+=s*s; bb+=t*t; ab+=s*t;
                for (int k=0;k<3;++k) {
                    u[k]+=3*s*pixels[i][k];
                    v[k]+=3*t*pixels[i][k];
                }
            }
            int det=aa*bb-ab*ab;
            if (!det) break;
            for (int k=0;k<3;++k) {
                low[k]=std::clamp((bb*u[k]-ab*v[k]+det/2)/det,0,255);
                high[k]=std::clamp((aa*v[k]-ab*u[k]+det/2)/det,0,255);
            }
            int old=error;
            fit(pack(low),pack(high));
            if (error==old) break;
        }
        // Refine on the actual 565 grid, including flat color blocks.
        for (int pass=0;pass<3 && error;++pass) {
            int old=error;
            for (int shift:{0,5,11}) for (int step:{-1,1}) {
                unsigned mask=shift==5?63:31;
                auto allowed=[&](unsigned c) {return ((c>>shift)&mask)+step<=mask;};
                if (allowed(a)) fit(a+step*(1<<shift),b);
                if (allowed(b)) fit(a,b+step*(1<<shift));
            }
            if (old==error) break;
        }
        return a|(uint64_t(b)<<16)|(uint64_t(indices)<<32);
    }
};

bool read(const std::filesystem::path& path,Face& face) {
    std::ifstream file(path,std::ios::binary);
    BITMAPFILEHEADER h{};
    BITMAPINFOHEADER info{};
    file.read(reinterpret_cast<char*>(&h),sizeof h);
    file.read(reinterpret_cast<char*>(&info),sizeof info);
    if (!file || h.bfType!=0x4d42 || h.bfOffBits!=54 || h.bfSize!=54+sizeof face ||
        info.biSize!=40 || info.biWidth!=128 || info.biHeight!=-128 || info.biBitCount!=32 ||
        info.biPlanes!=1 || info.biCompression!=BI_RGB) return false;
    file.read(reinterpret_cast<char*>(face.data()),sizeof face);
    return file && file.peek()==EOF;
}
}

int wmain(int argc,wchar_t** argv) {
    if (argc!=3) { std::cerr<<"Expected capture prefix and new DDS path\n"; return 2; }
    auto cube=std::make_unique<Cube>();
    constexpr const wchar_t* names[]={L"px",L"nx",L"py",L"ny",L"pz",L"nz"};
    for (unsigned f=0;f<6;++f)
        if (!read(std::wstring(argv[1])+L"-"+names[f]+L".bmp",(*cube)[f])) {
            std::cerr<<"Missing or malformed face "<<f<<"\n"; return 3;
        }
    std::vector<uint64_t> data;
    for (unsigned f=0;f<6;++f) for (unsigned mip=0;mip<levels;++mip) {
        unsigned w=size>>mip;
        Kernel ggx(mip);
        std::vector<DWORD> colors(w*w);
        for (unsigned y=0;y<w;++y) for (unsigned x=0;x<w;++x)
            colors[y*w+x]=mip ? ggx.filter(*cube,unit(direction(f,(2*x+1.f)/w-1,(2*y+1.f)/w-1))) : (*cube)[f][y*w+x];
        for (unsigned y=0;y<w;y+=4) for (unsigned x=0;x<w;x+=4) {
            Block block;
            for (unsigned i=0;i<16;++i)
                block.pixels[i]=rgb(colors[std::min(w-1,y+i/4)*w+std::min(w-1,x+i%4)]);
            data.push_back(block.encode());
        }
    }
    if (data.size()*8!=dds::faceBytes*6) return 4;
    auto file=CreateFileW(argv[2],GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return 5;
    DWORD wrote=0;
    bool ok=WriteFile(file,dds::header.data(),sizeof dds::header,&wrote,nullptr) && wrote==sizeof dds::header &&
        WriteFile(file,data.data(),dds::faceBytes*6,&wrote,nullptr) && wrote==dds::faceBytes*6;
    return CloseHandle(file) && ok ? 0 : 6;
}
