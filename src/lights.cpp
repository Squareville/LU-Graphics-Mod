#include "lights.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace lu {
namespace {
std::string trim(std::string s) {
    auto first=s.find_first_not_of(" \t\r");
    if (first==s.npos) return {};
    return s.substr(first,s.find_last_not_of(" \t\r")-first+1);
}
bool same(const std::string& a,const std::string& b) { return !_stricmp(a.c_str(),b.c_str()); }
float number(const std::string& s) {
    size_t end=0;
    float v=std::stof(s,&end);
    if (!std::isfinite(v) || end!=s.size()) throw std::invalid_argument("number");
    return v;
}
XYZ vector3(std::string s) {
    XYZ v;
    for (unsigned i=0;i<3;++i) {
        auto split=s.find(',');
        if ((i==2)!=(split==s.npos)) throw std::invalid_argument("vector");
        v[i]=number(trim(s.substr(0,split)));
        if (i<2) s.erase(0,split+1);
    }
    return v;
}
XYZ world(const lot::Transform& t,XYZ local) {
    XYZ p{};
    for (int i=0;i<3;++i) {
        p[i]=t.position[i];
        for (int j=0;j<3;++j) p[i]+=t.scale*t.rotation[i][j]*local[j];
    }
    return p;
}
bool normalize(XYZ& a) {
    float length=std::hypot(a[0],a[1],a[2]);
    if (!std::isfinite(length) || length<=0) return false;
    for (auto& v:a) v/=length;
    return true;
}
XYZ rotate(const lot::Transform& t,XYZ local) {
    XYZ v{};
    for (int i=0;i<3;++i) for(int j=0;j<3;++j) v[i]+=t.rotation[i][j]*local[j];
    return v;
}
bool orient(XYZ normal,XYZ& up) {
    if (!normalize(up)) return false;
    float projection=0;
    for (int i=0;i<3;++i) projection+=normal[i]*up[i];
    if (std::abs(projection)>=1.f-std::numeric_limits<float>::epsilon()) return false;
    for (int i=0;i<3;++i) up[i]-=normal[i]*projection;
    return normalize(up);
}
struct Match {
    const Attachment* rule;
    uint64_t object;
    unsigned count=0;
    XYZ position{},direction{},up{};
};
struct Collector {
    LightCatalog& catalog;
    std::vector<Match> matches;
    static bool report(void* ctx,uint64_t object,int id,const char* node,bool root,const lot::Transform& t) {
        auto& c=*static_cast<Collector*>(ctx);
        auto rules=c.catalog.rules.find(id);
        if (rules==c.catalog.rules.end()) return false;
        auto fx=c.catalog.emitters.find(id);
        bool descend=false;
        for (auto& rule:rules->second) {
            auto& key=rule.name;
            descend|=!key.empty();
            auto record=[&](XYZ offset,XYZ direction,XYZ up) {
                auto it=std::find_if(c.matches.rbegin(),c.matches.rend(),[&](auto& m){
                    return m.object==object && m.rule==&rule;
                });
                if (it==c.matches.rend()) c.matches.push_back({&rule,object,1,world(t,offset),rotate(t,direction),rotate(t,up)});
                else {
                    if (!it->count) {
                        it->position=world(t,offset);
                        it->direction=rotate(t,direction);
                        it->up=rotate(t,up);
                    }
                    ++it->count;
                }
            };
            // Register unresolved targets too, so a typo is reported only
            // once the corresponding LOT actually appears in the scene.
            if (root && !key.empty() && std::none_of(c.matches.begin(),c.matches.end(),
                    [&](auto& m){ return m.object==object && m.rule==&rule; }))
                c.matches.push_back({&rule,object});
            if (key.empty() ? root : node && !_stricmp(node,key.c_str())) record(rule.light.position,rule.light.direction,rule.light.up);
            if (key.empty() || fx==c.catalog.emitters.end()) continue;
            for (auto& e:fx->second) {
                if (!same(key,e.name) || !(e.bone.empty() ? root : node && !_stricmp(node,e.bone.c_str()))) continue;
                XYZ offset{},direction{},up{};
                for (int i=0;i<3;++i) {
                    offset[i]=e.matrix[12+i];
                    for (int j=0;j<3;++j) {
                        offset[i]+=rule.light.position[j]*e.matrix[4*j+i];
                        direction[i]+=rule.light.direction[j]*e.matrix[4*j+i];
                        up[i]+=rule.light.up[j]*e.matrix[4*j+i];
                    }
                }
                record(offset,direction,up);
            }
        }
        return descend;
    }
};
}
float LocalLight::extent(float cosine) const {
    // A range-limited cone is a spherical sector. If the support direction
    // falls outside it, the furthest point is on the outer rim or the apex.
    // Enclose the panel and its influence with a sphere for conservative culling.
    if (type==LightType::area) return range+.5f*std::hypot(width,height);
    if (type!=LightType::spot || cosine>=outerCos) return range;
    cosine=std::clamp(cosine,-1.f,1.f);
    float rim=cosine*outerCos+std::sqrt((1-cosine*cosine)*(1-outerCos*outerCos));
    return range*std::max(0.f,rim);
}
float LocalLight::cameraFade(const XYZ& viewPosition) const {
    if (drawDistance==0) return 1;
    auto [x,y,z]=viewPosition;
    float distance=std::hypot(x,y,z);
    if (distance>=drawDistance) return 0;
    if (distance<=.8f*drawDistance) return 1;
    float t=(1-distance/drawDistance)*5;
    return t*t*(3-2*t);
}

void LightCatalog::warn(const std::string& line) {
    if (warnings.insert(line).second && !directory.empty()) {
        std::error_code error;
        std::filesystem::create_directory(directory/"Logs",error);
        std::ofstream(directory/"Logs"/"LU-Lights.log",std::ios::app)<<line<<'\n';
    }
}
bool LightCatalog::load(const wchar_t* ini) {
    directory=std::filesystem::path(ini).parent_path();
    emitters.clear();
    std::ifstream input(directory/"Data/Emitters.tsv");
    if (!input) warn("Missing Data/Emitters.tsv");
    std::string line;
    while (std::getline(input,line)) {
        std::istringstream in(line);
        int id;
        Emitter e;
        if (!(in>>id) || in.get()!='\t' || !std::getline(in,e.name,'\t') || !std::getline(in,e.bone,'\t')) continue;
        for (float& v:e.matrix) if (!(in>>v) || !std::isfinite(v)) { in.setstate(std::ios::failbit); break; }
        if (in && !e.name.empty()) emitters[id].push_back(e);
    }
    return reload();
}
bool LightCatalog::reload() {
    warnings.clear();
    std::ifstream input(directory/"Lights.ini");
    if (!input) { warn("Could not open Lights.ini"); return false; }
    decltype(rules) next;
    std::string line,section;
    Attachment item;
    std::set<std::string> fields;
    unsigned row=0;
    auto finish=[&] {
        if (section.empty()) return;
        if (item.lot<=0 || !fields.contains("color") || item.light.radius<=0 ||
            item.light.range<=0 || item.light.drawDistance<0 || item.light.intensity<0) throw std::invalid_argument("invalid light");
        auto& light=item.light;
        if (light.type!=LightType::point && !normalize(light.direction))
            throw std::invalid_argument("invalid direction");
        if (light.type==LightType::area) {
            if (light.width<=0 || light.height<=0 || !orient(light.direction,light.up) ||
                !std::isfinite(light.extent(1)) || fields.contains("radius"))
                throw std::invalid_argument("area needs positive Width/Height, independent Up and Direction, and no Radius");
        } else if (fields.contains("width") || fields.contains("height") || fields.contains("up") || fields.contains("twosided"))
            throw std::invalid_argument("rectangle fields require Type=Area");
        if (light.type==LightType::spot) {
            if (light.innerAngle<0 || light.outerAngle>180)
                throw std::invalid_argument("invalid spotlight direction or angle");
            constexpr float radians=std::numbers::pi_v<float>/360;
            light.innerCos=std::cos(light.innerAngle*radians);
            light.outerCos=std::cos(light.outerAngle*radians);
            if (light.outerAngle<=light.innerAngle || light.innerCos<=light.outerCos)
                throw std::invalid_argument("expected 0 <= InnerAngle < OuterAngle <= 180");
        } else if ((light.type==LightType::point && fields.contains("direction")) || fields.contains("innerangle") || fields.contains("outerangle"))
            throw std::invalid_argument("cone fields require Type=Spot");
        next[item.lot].push_back(item);
    };
    try {
        while (std::getline(input,line)) {
            ++row;
            line=trim(line.substr(0,line.find(';')));
            if (line.empty() || line.front()=='#') continue;
            if (line.front()=='[' && line.back()==']') {
                finish();
                section=trim(line.substr(1,line.size()-2));
                fields.clear();
                item={};
                if (section.empty()) throw std::invalid_argument("section");
                continue;
            }
            auto sep=line.find('=');
            if (section.empty() || sep==line.npos) throw std::invalid_argument("assignment");
            auto key=trim(line.substr(0,sep)), value=trim(line.substr(sep+1));
            for (char& ch:key) ch=char(std::tolower((unsigned char)ch));
            if (!fields.insert(key).second) throw std::invalid_argument("duplicate key");
            auto& light=item.light;
            if (key=="target") {
                auto slash=value.find('/');
                size_t end;
                auto id=value.substr(0,slash);
                item.lot=std::stoi(id,&end);
                if (end!=id.size()) throw std::invalid_argument("LOT");
                if (slash!=value.npos) {
                    item.name=trim(value.substr(slash+1));
                    if (item.name.empty()) throw std::invalid_argument("node");
                }
            } else if (key=="type") {
                if (same(value,"area")) light.type=LightType::area;
                else if (same(value,"spot")) light.type=LightType::spot;
                else if (!same(value,"point")) throw std::invalid_argument("unknown light type");
            } else if (key=="up") light.up=vector3(value);
            else if (key=="width") light.width=number(value);
            else if (key=="height") light.height=number(value);
            else if (key=="twosided" && (value=="0" || value=="1")) light.twoSided=value=="1";
            else if (key=="direction") light.direction=vector3(value);
            else if (key=="innerangle") light.innerAngle=number(value);
            else if (key=="outerangle") light.outerAngle=number(value);
            else if (key=="offset") light.position=vector3(value);
            else if (key=="color") {
                light.color=vector3(value);
                for (auto& v:light.color) {
                    if (v<0 || v>255) throw std::invalid_argument("color");
                    v/=255;
                }
            } else if (key=="intensity") light.intensity=number(value);
            else if (key=="range") light.range=number(value);
            else if (key=="drawdistance") light.drawDistance=number(value);
            else if (key=="radius") light.radius=number(value);
            else if (key=="affectunlit" && (value=="0" || value=="1")) light.unlit=value=="1";
            else if (key=="affectterrain" && (value=="0" || value=="1")) light.affectTerrain=value=="1";
            else throw std::invalid_argument("unknown key or bad switch");
        }
        finish();
        if (input.bad()) throw std::runtime_error("read error");
    } catch (const std::exception& e) {
        warn("Lights.ini line "+std::to_string(row)+" ["+section+"] "+e.what());
        return false;
    }
    rules.swap(next);
    return true;
}
std::vector<LocalLight> LightCatalog::resolve(lot::VisitTransforms visit) {
    std::vector<LocalLight> lights;
    if (rules.empty()) return lights;
    Collector collector{*this,{}};
    lot::Stats stats{};
    if (!visit || visit(&collector,Collector::report,&stats) || stats.faults) {
        warn("Cannot resolve light anchors. Check LUGraphics in lucurateloadorder.luc and scene traversal.");
        return lights;
    }
    for (auto& match:collector.matches) {
        if (match.count!=1) {
            warn(std::string(match.count ? "Ambiguous Target=" : "Missing Target=")+
                std::to_string(match.rule->lot)+"/"+match.rule->name);
            continue;
        }
        if (!std::all_of(match.position.begin(),match.position.end(),[](float f){return std::isfinite(f);})) continue;
        auto light=match.rule->light;
        light.position=match.position;
        if (light.type!=LightType::point) {
            light.direction=match.direction;
            if (!normalize(light.direction)) continue;
        }
        if (light.type==LightType::area) {
            light.up=match.up;
            if (!orient(light.direction,light.up)) continue;
        }
        lights.push_back(light);
    }
    return lights;
}
std::string LightCatalog::describe(int id) const {
    std::string result;
    auto fx=emitters.find(id);
    if (fx!=emitters.end()) for (auto& e:fx->second)
        result+=" | Target="+std::to_string(id)+"/"+e.name;
    return result;
}
}
