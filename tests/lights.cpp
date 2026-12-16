#include "../src/lights.h"
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <cstdlib>

static void check(bool ok,const char* msg) {
    if (!ok) { std::fprintf(stderr,"%s\n",msg); std::exit(1); }
}
static bool duplicate;
static int visit(void* ctx,lot::TransformReport report,lot::Stats*) {
    lot::Transform t{{{0,-1,0},{1,0,0},{0,0,1}},{10,20,30},2};
    check(!report(ctx,77,123,"root",true,t),"ignore unrelated trees");
    for (unsigned i:{1,2}) {
        t.position[2]=float(30+i);
        if (report(ctx,i,7393,"SceneNode",true,t)) {
            report(ctx,i,7393,"Sword_Export",false,t);
            if (duplicate) report(ctx,i,7393,"KNIGHT_LVL3_SWORD",false,t);
        }
    }
    return 0;
}
int wmain(int argc,wchar_t** argv) {
    check(argc==2,"source INI");
    lu::LightCatalog c;
    check(c.load(argv[1]),"load shipped definitions");
    check(c.describe(7393).find("Target=7393/knight_lvl3_sword1")!=std::string::npos,"inspector");
    auto lights=c.resolve(visit);
    check(lights.size()==2 && lights[0].unlit && lights[0].color[2]==1,"two equipped instances");
    auto light=lights[0];
    check(light.drawDistance==160 && light.cameraFade({0,0,128})==1,"full through 80 percent");
    check(std::abs(light.cameraFade({0,144,0})-.5f)<.00001f,"fade midpoint");
    check(light.cameraFade({96,0,128})==0 && light.cameraFade({0,0,161})==0,"radial cutoff");
    check(light.cameraFade({0,0,80})==1,"return to full brightness");
    auto p=lights[0].position;
    check(std::abs(p[0]-5.5f)<.001f && std::abs(p[1]-20.08f)<.001f && std::abs(p[2]-30.94f)<.001f,"world placement");
    c.directory=std::filesystem::current_path();
    duplicate=true;
    check(c.resolve(visit).empty() && c.warnings.size()==1,"ambiguous node and emitter");
    duplicate=false;
    std::ofstream("LU-Lights.ini")<<"[a]\nTarget=7393\nColor=1,2,3\n[b]\nTarget=7393/sword_export\nColor=4,5,6\n"
        "[c]\nTarget=7393/KNIGHT_LVL3_SWORD\nColor=0,0,255\nOffset=1,0,0\n";
    check(c.reload(),"reload");
    lights=c.resolve(visit);
    check(lights.size()==6 && lights[0].cameraFade({1000,0,0})==1 && !lights[0].unlit,"root, node, and emitter per instance");
    check(std::count_if(lights.begin(),lights.end(),[](const auto& light) {
        return light.color[2]==1 && std::abs(light.position[0]-3.5f)<.001f;
    })==2,"emitter local offset on both instances");
    std::ofstream("LU-Lights.ini")<<"[bad]\nTarget=7393\nColor=0,1,2\nRadius=0\n";
    check(!c.reload() && c.resolve(visit).size()==6,"reject invalid reload atomically");
    check(c.resolve(nullptr).empty(),"missing provider");
}
