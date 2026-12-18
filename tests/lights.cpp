#include "../src/geometry.h"
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <cstdlib>

static void check(bool ok,const char* msg) {
    if (!ok) { std::fprintf(stderr,"%s\n",msg); std::exit(1); }
}
static float targetRate;
static int pulse(void* ctx,lot::TransformReport report,lot::Stats*,lot::EmitterReport emit) {
    lot::Transform t{{{1,0,0},{0,1,0},{0,0,1}},{0,0,0},1};
    report(ctx,1,7393,"root",true,t);
    report(ctx,2,7393,"root",true,t);
    if (targetRate>=0) emit(ctx,1,"knight_lvl3_sword",targetRate);
    emit(ctx,2,"knight_lvl3_sword",.25f);
    return 0;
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
static void checkTerrainReceivers() {
    using namespace lu;
    static constexpr ReplayMaterial materials[]{
#include "../src/generated/replay_materials.inc"
    };
    LocalLight probe;
    probe.unlit=true;
    int terrainCount=0;
    for (auto& m:materials) {
        probe.affectTerrain=true;
        check(m.receives(probe),"default terrain inclusion with unlit enabled");
        probe.affectTerrain=false;
        if (!m.receives(probe)) {
            ++terrainCount;
            check(m.caster==Caster::other && m.terrain<0,"preserve props and terrain-scaled bricks");
        }
    }
    check(terrainCount==32,"stock terrain shader pairs");
}

int wmain(int argc,wchar_t** argv) {
    check(argc==2,"source INI");
    lu::LightCatalog c;
    check(c.load(argv[1]),"load shipped definitions");
    check(c.describe(7393).find("Target=7393/knight_lvl3_sword1")!=std::string::npos,"inspector");
    checkTerrainReceivers();
    static float origin;
    auto flash=[&](int ms,float event) {
        targetRate=event;
        origin=float(ms);
        return c.resolve(nullptr,[](void* ctx,lot::TransformReport report,lot::Stats*,lot::EmitterReport emit) {
            lot::Transform tr{{{1,0,0},{0,1,0},{0,0,1}},{1,2,3},1};
            tr.position[0]=origin;
            for (unsigned id:{1,2}) {
                report(ctx,id,7516,"root",true,tr);
                report(ctx,id,7516,"loc_ranged1",false,tr);
                report(ctx,id,7516,"ripple_gun_blast",false,tr);
            }
            if (targetRate>=0) emit(ctx,1,"ripple_gun_blast",targetRate);
            emit(ctx,2,"ripple_gun_blast",0);
            return 0;
        },lu::LightCatalog::Clock::time_point{}+std::chrono::milliseconds(ms));
    };
    check(flash(0,0).empty(),"idle Zipgun");
    auto launch=flash(10,1);
    check(launch.size()==1 && launch[0].position==lu::XYZ{10,2,3} && launch[0].intensity==8,"start at live tip");
    auto mid=flash(260,0);
    check(mid.size()==1 && mid[0].position==lu::XYZ{10,3.2f,11} && mid[0].intensity==8,"frozen path midpoint");
    check(flash(448,1).size()==2 && flash(509,0).at(0).intensity==8,"overlapping travel without early peak");
    auto peak=flash(510,0);
    check(peak.size()==2 && peak.back().intensity==8 && peak.front().intensity==80 && peak.front().range==24 &&
          peak.front().position==lu::XYZ{10,4.4f,19},"first blast stays at its original endpoint");
    check(std::abs(flash(585,0).at(0).intensity-40)<.001f && flash(660,0).size()==1,"fade and cutoff");
    check(flash(948,0).at(0).position[0]==448,"second blast survives the first delay");
    check(flash(1100,1).size()==1 && flash(1120,-1).empty() && flash(1600,0).empty(),"lost owner cancels flash");
    check(c.resolve([](void* ctx,lot::TransformReport report,lot::Stats*) {
        report(ctx,1,7516,"ripple_gun_blast",true,{});
        report(ctx,1,7516,"loc_ranged1",false,{});
        return 0;
    }).empty(),"no static Zipgun on legacy companion");
    auto shield=c.resolve(nullptr,[](void* ctx,lot::TransformReport report,lot::Stats*,lot::EmitterReport emit) {
        lot::Transform tr{{{0,1,0},{-1,0,0},{0,0,1}},{1,4,3},1};
        for (unsigned id:{1,2}) report(ctx,id,7516,"loc_ranged1",true,tr);
        emit(ctx,2,"loc_ranged1",1);
        return 0;
    });
    check(shield.size()==1 && shield[0].position==lu::XYZ{1,4.25f,3} && shield[0].range==18 &&
          shield[0].unlit && shield[0].affectTerrain,"shield follows only the raised active item");
    check(flash(1700,0).empty(),"shield release leaves no delayed flash");
    auto vendor=c.resolve([](void* ctx,lot::TransformReport report,lot::Stats*) {
        lot::Transform t{{{1,0,0},{0,1,0},{0,0,1}},{0,0,0},1};
        report(ctx,42,4897,"SceneNode",true,t);
        report(ctx,42,4897,"S01__Walkway_32",false,t);
        return 0;
    });
    check(vendor.size()==1 && vendor[0].type==lu::LightType::area,"shipped Red Blocks panel");
    const auto& panel=vendor.front();
    check(panel.position==lu::XYZ{-113.286636f,8.915568f,39.883587f} &&
          panel.direction==lu::XYZ{0,-1,0} && std::abs(panel.up[2]+.971181f)<.0001f &&
          panel.width==3.98f && panel.height==11.14f && !panel.twoSided,"Red Blocks placement");
    check(!c.rules.contains(7520),"no shipped Space Marauder spotlight");
    auto beams=c.resolve([](void* ctx,lot::TransformReport report,lot::Stats*) {
        lot::Transform t{{{0,-1,0},{1,0,0},{0,0,1}},{2,3,4},2};
        report(ctx,123,7309,"assembly_building_loc",false,t);
        return 0;
    });
    check(beams.size()==1 && beams[0].type==lu::LightType::spot && !beams[0].unlit,"Brick Annex entrance spotlight");
    auto& beam=beams[0];
    check(beam.direction==lu::XYZ{1,0,0} && std::abs(beam.position[0]+34.96f)<.0001f &&
          std::abs(beam.position[1]+31.36f)<.0001f && std::abs(beam.position[2]-22.62f)<.0001f,"spot orientation follows node rotation");
    check(beam.extent(-1)==0 && beam.extent(1)==beam.range &&
          std::abs(beam.extent(0)-beam.range*.290285f)<.001f,"sector bounds");
    auto lights=c.resolve(visit);
    check(lights.size()==2 && lights[0].affectTerrain && lights[0].unlit && lights[0].color[2]==1,"two equipped instances");
    check(lights[0].intensity==2,"steady fallback with legacy companion");
    auto pulses=c.resolve(visit,[](void* ctx,lot::TransformReport report,lot::Stats* stats,lot::EmitterReport emit) {
        visit(ctx,report,stats);
        emit(ctx,2,"knight_lvl3_sword",.25f);
        emit(ctx,1,"knight_lvl3_sword1",1);
        return 0;
    });
    check(pulses.size()==1 && pulses[0].position==lights[1].position && pulses[0].intensity==.5f,
          "only active matching primary follows the live rate");
    using namespace std::chrono;
    auto sample=[&](int ms,float rate) {
        targetRate=rate;
        return c.resolve(visit,pulse,lu::LightCatalog::Clock::time_point{}+milliseconds(ms));
    };
    check(c.reload(),"reset playback");
    check(sample(0,0).size()==1,"initial emission gap");
    const float decay=std::exp(-.15f/c.rules.at(7393).front().followSmoothing);
    auto step=sample(150,1);
    check(step.size()==2 && std::abs(step[0].intensity-2*(1-decay))<.00001f &&
          step[1].intensity==.5f,"independent exponential response");
    check(c.reload(),"reload clears smoothing");
    sample(200,0);
    for (int ms=210;ms<350;ms+=10) sample(ms,1);
    check(std::abs(sample(350,1)[0].intensity-step[0].intensity)<.00001f,"frame rate independence");
    check(std::abs(sample(500,0)[0].intensity-step[0].intensity*decay)<.00001f,
          "smooth playing emitter during emission gap");
    check(sample(510,-1).size()==1 && sample(520,1)[0].intensity==2,"inactive clears history immediately");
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
    std::ofstream("lights.ini")
        <<"[a]\nTarget=7393\nColor=1,2,3\nAffectTerrain=0\n"
        "[b]\nTarget=7393/sword_export\nColor=4,5,6\nAffectTerrain=1\n"
        "[c]\nTarget=7393/KNIGHT_LVL3_SWORD\nColor=0,0,255\nOffset=1,0,0\n";
    check(c.reload(),"reload");
    lights=c.resolve(visit);
    const auto& rules=c.rules.at(7393);
    check(rules.size()==3 && !rules[0].light.affectTerrain && rules[1].light.affectTerrain &&
          rules[2].light.affectTerrain,"terrain off, on, and default");
    check(std::count_if(lights.begin(),lights.end(),[](const auto& l) {
        return !l.affectTerrain;
    })==2,"terrain excluded on both root instances");
    check(lights.size()==6 && lights[0].cameraFade({1000,0,0})==1 && !lights[0].unlit,"root, node, and emitter per instance");
    check(std::count_if(lights.begin(),lights.end(),[](const auto& light) {
        return light.color[2]==1 && std::abs(light.position[0]-3.5f)<.001f;
    })==2,"emitter local offset on both instances");
    std::ofstream("lights.ini")<<"[bad]\nTarget=7393\nColor=0,1,2\nRadius=0\n";
    check(!c.reload() && c.resolve(visit).size()==6,"reject invalid reload atomically");
    std::ofstream("lights.ini")<<"[spot]\nTarget=7393/knight_lvl3_sword\nColor=255,255,255\nType=Spot\nDirection=0,0,2\n";
    check(c.reload(),"emitter spot");
    beams=c.resolve(visit);
    check(beams.size()==2 && beams[0].direction==lu::XYZ{0,-1,0},"rotate emitter then root");
    for (auto invalid:{"TravelIntensity=-1","TravelIntensity=8","BurstDelay=-1","BurstDelay=0.5","BurstDuration=0","BurstDuration=0.15","FollowSmoothing=-1","FollowSmoothing=nan","Direction=0,0,0","InnerAngle=50","InnerAngle=-5","OuterAngle=190","Type=bad","AffectTerrain=2","FollowEmitter=2","FollowEmitter=1"}) {
        std::ofstream("lights.ini")<<"[bad]\nTarget=1\nColor=1,1,1\nType=Spot\n"<<invalid<<"\n";
        check(!c.reload() && c.resolve(visit).size()==2,"invalid setting preserves last good lights");
    }
    for (auto smoothing:{"","FollowSmoothing=0"}) {
        std::ofstream("lights.ini")<<"[direct]\nTarget=7393/knight_lvl3_sword\nColor=1,1,1\nFollowEmitter=1\n"<<smoothing;
        check(c.reload(),"direct playback");
        check(sample(600,1)[0].intensity==1 && sample(610,0).size()==1,"default and zero bypass smoothing");
    }
    std::ofstream("lights.ini")<<"[panel]\nTarget=7393/knight_lvl3_sword\nColor=255,255,255\n"
        "Type=Area\nWidth=4\nHeight=3\nUp=0,2,1\nTwoSided=1\n";
    check(c.reload(),"area load");
    auto panels=c.resolve(visit);
    check(panels.size()==2 && panels[0].type==lu::LightType::area && panels[0].twoSided &&
          panels[0].direction==lu::XYZ{0,-1,0} && panels[0].up==lu::XYZ{0,0,-1} &&
          panels[0].extent(0)==14.5f,"area orientation, bounds and instancing");
    for (auto invalid:{"Width=0","Width=1\nUp=0,0,1","Width=1\nTwoSided=2","Width=1\nInnerAngle=1",
                       "Width=1\nRadius=1","Width=-1","Width=1\nDirection=0,0,0",""}) {
        std::ofstream("lights.ini")<<"[bad]\nTarget=1\nColor=1,1,1\nType=Area\nHeight=1\n"<<invalid<<"\n";
        check(!c.reload() && c.resolve(visit).size()==2,"invalid panel preserves last good lights");
    }
    check(c.resolve(nullptr).empty(),"missing provider");

    std::filesystem::create_directories("presets");
    const auto preset="presets/shared.ini";
    std::ofstream(preset)<<"[Preset]\nType=Spot\nColor=255,0,0\nIntensity=2\nRange=8\n"
                             "Direction=0,0,2\nAffectTerrain=0\n";
    std::ofstream("lights.ini")<<"[a]\nTarget=7393\nIntensity=3\nPreset=Shared\nAffectTerrain=1\n"
                                   "[b]\nPreset=shared\nTarget=7393\nOffset=1,0,0\nColor=0,0,255\n";
    check(c.reload(),"load shared spot preset");
    auto placed=c.rules.at(7393);
    check(placed.size()==2 && placed[0].light.type==lu::LightType::spot &&
          placed[0].light.intensity==3 && placed[0].light.color[0]==1 && placed[0].light.affectTerrain &&
          placed[1].light.intensity==2 && placed[1].light.color[2]==1 && !placed[1].light.affectTerrain &&
          placed[1].light.direction==lu::XYZ{0,0,1} && placed[1].light.position[0]==1,
          "independent overrides before and after preset");
    std::ofstream(preset)<<"[Preset]\nColor=255,255,255\nRange=16\n";
    check(c.reload() && c.rules.at(7393)[0].light.range==16 && c.rules.at(7393)[1].light.range==16,
          "reread presets on reload");
    for (auto invalid:{"[Preset]\nPreset=Shared\nColor=1,1,1\n","[Preset]\nTarget=9\nColor=1,1,1\n",
                      "[Preset]\nColor=1,1,1\nRange=-1\n","[Wrong]\nColor=1,1,1\n",
                      "[Preset]\nColor=1,1,1\n[Preset]\nColor=0,0,0\n","[Preset]\nColor=1,1,1\nCOLOR=2,2,2\n"}) {
        std::ofstream(preset)<<invalid;
        check(!c.reload() && c.rules.at(7393)[1].light.range==16 &&
              c.warnings.begin()->find("shared.ini")!=std::string::npos,"bad preset preserves last good lights");
    }
    std::ofstream(preset)<<"[Preset]\nType=Point\nColor=1,2,3\n";
    for (auto invalid:{"Preset=Missing","Preset=../Shared","Preset=","Preset=Shared\nInnerAngle=25",
                       "Preset=Shared\nPreset=Shared"}) {
        std::ofstream("lights.ini")<<"[a]\nTarget=1\nColor=1,2,3\n[b]\nTarget=2\n"<<invalid<<"\n";
        check(!c.reload() && c.rules.size()==1 && c.rules.at(7393).size()==2,
              "bad placement preserves last good lights");
    }
}
