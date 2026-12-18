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
    float weight=-1; // No live sample. A playing emitter may report zero.
    XYZ origin{};
    unsigned origins=0;
};
struct Collector {
    LightCatalog& catalog;
    std::vector<Match> matches;
    static void emitter(void* ctx,uint64_t object,const char* name,float weight) {
        auto& c=*static_cast<Collector*>(ctx);
        if (!std::isfinite(weight) || weight<0 || weight>1) return;
        for (auto& m:c.matches)
            if (m.object==object && (m.rule->followEmitter || m.rule->burstDuration>0) && same(m.rule->name,name)) m.weight=weight;
    }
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
            if (rule.travelIntensity>0 && node && !_stricmp(node,"loc_ranged1")) {
                for (auto& m:c.matches) if (m.object==object && m.rule==&rule) {
                    m.origin=world(t,{});
                    ++m.origins;
                }
            }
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
        std::filesystem::create_directory(directory/"logs",error);
        std::ofstream(directory/"logs"/"LU-Lights.log",std::ios::app)<<line<<'\n';
    }
}
bool LightCatalog::load(const wchar_t* ini) {
    directory=std::filesystem::path(ini).parent_path();
    emitters.clear();
    std::ifstream input(directory/"data/emitters.tsv");
    if (!input) warn("Missing data/emitters.tsv");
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
namespace {
std::string lower(std::string s) {
    for (char& ch:s) ch=char(std::tolower((unsigned char)ch));
    return s;
}
struct Field {
    std::string value;
    unsigned row;
};
using Fields=std::unordered_map<std::string,Field>;
struct Section {
    std::string name;
    unsigned row;
    Fields fields;
};

std::vector<Section> readSections(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open file");
    std::vector<Section> sections;
    std::string line;
    unsigned row=0;
    while (std::getline(input,line)) {
        ++row;
        line=trim(line.substr(0,line.find(';')));
        if (line.empty() || line.front()=='#') continue;
        if (line.front()=='[' && line.back()==']') {
            auto name=trim(line.substr(1,line.size()-2));
            if (name.empty()) throw std::invalid_argument("empty section at line "+std::to_string(row));
            sections.push_back({name,row,{}});
            continue;
        }
        auto sep=line.find('=');
        if (sections.empty() || sep==line.npos)
            throw std::invalid_argument("expected assignment at line "+std::to_string(row));
        auto key=lower(trim(line.substr(0,sep)));
        if (!sections.back().fields.emplace(key,Field{trim(line.substr(sep+1)),row}).second)
            throw std::invalid_argument("duplicate "+key+" at line "+std::to_string(row));
    }
    if (input.bad()) throw std::runtime_error("read error");
    return sections;
}

Attachment parseLight(const Fields& fields,bool preset) {
    Attachment item;
    auto& light=item.light;
    for (const auto& [key,field]:fields) {
        const auto& value=field.value;
        try {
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
            else if (key=="travelintensity") {
                item.travelIntensity=number(value);
                if (item.travelIntensity<0) throw std::invalid_argument("negative travel intensity");
            }
            else if (key=="burstdelay") {
                item.burstDelay=number(value);
                if (item.burstDelay<0) throw std::invalid_argument("negative burst delay");
            }
            else if (key=="burstduration") {
                item.burstDuration=number(value);
                if (!(item.burstDuration>0)) throw std::invalid_argument("expected positive seconds");
            }
            else if (key=="followsmoothing") {
                item.followSmoothing=number(value);
                if (item.followSmoothing<0) throw std::invalid_argument("negative smoothing time");
            }
            else if (key=="followemitter" && (value=="0" || value=="1")) item.followEmitter=value=="1";
            else if (key=="affectterrain" && (value=="0" || value=="1")) light.affectTerrain=value=="1";
            else throw std::invalid_argument("unknown key or bad switch");
        } catch (const std::exception& e) {
            throw std::invalid_argument(key+" at line "+std::to_string(field.row)+": "+e.what());
        }
    }
    if ((!preset && item.lot<=0) || !fields.contains("color") || item.light.radius<=0 ||
        item.light.range<=0 || item.light.drawDistance<0 || item.light.intensity<0) throw std::invalid_argument("invalid light");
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
    return item;
}

// Only referenced presets are opened. Keep raw fields until after merging so
// local overrides are independent of key order and vectors normalize once.
struct PresetCache {
    std::filesystem::path directory;
    std::unordered_map<std::string,Fields> loaded;

    const Fields& get(const std::string& name) {
        auto id=lower(name);
        if (auto it=loaded.find(id);it!=loaded.end()) return it->second;
        if (id.empty() || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=id.npos)
            throw std::invalid_argument("expected a preset name without a path or extension");
        auto path=directory/(id+".ini");
        try {
            auto sections=readSections(path);
            if (sections.size()!=1 || !same(sections.front().name,"Preset"))
                throw std::invalid_argument("expected one [Preset] section");
            auto& fields=sections.front().fields;
            if (fields.contains("preset") || fields.contains("target"))
                throw std::invalid_argument("Preset and Target belong in lights.ini");
            parseLight(fields,true);
            return loaded.emplace(id,std::move(fields)).first->second;
        } catch (const std::exception& e) {
            throw std::invalid_argument("presets/"+id+".ini: "+e.what());
        }
    }
};
}

bool LightCatalog::reload() {
    warnings.clear();
    decltype(rules) next;
    bool playback=false;
    PresetCache presets{directory/"presets",{}};
    std::string context="lights.ini";
    try {
        for (auto& section:readSections(directory/"lights.ini")) {
            context="lights.ini line "+std::to_string(section.row)+" ["+section.name+"]";
            auto& fields=section.fields;
            if (auto ref=fields.extract("preset");ref) {
                const auto& inherited=presets.get(ref.mapped().value);
                fields.insert(inherited.begin(),inherited.end());
            }
            auto item=parseLight(fields,false);
            bool sword=item.lot==7393 && same(item.name,"knight_lvl3_sword");
            bool shield=item.lot==7516 && same(item.name,"loc_ranged1");
            if (item.followEmitter && !sword && !shield)
                throw std::invalid_argument("FollowEmitter requires Target=7393/knight_lvl3_sword or 7516/loc_ranged1");
            bool blast=item.lot==7516 && same(item.name,"ripple_gun_blast");
            if (blast!=(item.burstDuration>0) || (!blast && fields.contains("burstdelay")) ||
                (blast && item.light.type!=LightType::point))
                throw std::invalid_argument("Zipgun bursts require a point light, Target=7516/ripple_gun_blast and positive BurstDuration");
            if (item.travelIntensity>0 && (!blast || item.burstDelay<=0))
                throw std::invalid_argument("TravelIntensity requires a Zipgun burst with positive BurstDelay");
            playback|=item.followEmitter || item.burstDuration>0;
            next[item.lot].push_back(std::move(item));
        }
    } catch (const std::exception& e) {
        warn(context+": "+e.what());
        return false;
    }
    current.clear();
    previous.clear();
    bursts.clear();
    priorBursts.clear();
    needsLive=playback;
    rules.swap(next);
    return true;
}
std::vector<LocalLight> LightCatalog::resolve(lot::VisitTransforms visit,lot::VisitLights live,Clock::time_point now) {
    // Keep history only for uninterrupted playback of the same light on the same object.
    priorBursts.swap(bursts);
    bursts.clear();
    previous.swap(current);
    current.clear();
    float dt=std::chrono::duration<float>(now-lastSample).count();
    lastSample=now;
    std::vector<LocalLight> lights;
    if (rules.empty()) return lights;
    Collector collector{*this,{}};
    lot::Stats stats{};
    bool follow=live && needsLive;
    int result=follow ? live(&collector,Collector::report,&stats,Collector::emitter)
                      : visit ? visit(&collector,Collector::report,&stats) : 1;
    if (result || stats.faults) {
        warn("Cannot resolve light anchors. Check LUGraphics in lucurateloadorder.luc and scene traversal.");
        return lights;
    }
    for (auto& match:collector.matches) {
        if (match.rule->burstDuration>0 && match.weight<0) continue;
        if (match.count!=1) {
            warn(std::string(match.count ? "Ambiguous Target=" : "Missing Target=")+
                std::to_string(match.rule->lot)+"/"+match.rule->name);
            continue;
        }
        if (!std::all_of(match.position.begin(),match.position.end(),[](float f){return std::isfinite(f);})) continue;
        auto light=match.rule->light;
        if (match.rule->burstDuration>0) {
            // Consecutive effects can start closer together than the delay.
            if (match.weight>0) {
                // Freeze both ends before recoil. Missing or ambiguous tips still allow the endpoint flash.
                bool travel=match.origins==1 && std::all_of(match.origin.begin(),match.origin.end(),
                    [](float v){return std::isfinite(v);});
                priorBursts.push_back({match.rule,match.object,now,match.position,match.origin,travel});
            }
            for (auto& b:priorBursts) {
                if (b.rule!=match.rule || b.object!=match.object) continue;
                float age=std::chrono::duration<float>(now-b.start).count();
                if (age>=b.rule->burstDelay+b.rule->burstDuration) continue;
                bursts.push_back(b);
                if (age<b.rule->burstDelay) {
                    if (!b.travel) continue;
                    float t=age/b.rule->burstDelay;
                    for (int i=0;i<3;++i) light.position[i]=std::lerp(b.origin[i],b.position[i],t);
                    light.intensity=b.rule->travelIntensity;
                } else {
                    float t=1-(age-b.rule->burstDelay)/b.rule->burstDuration;
                    light.position=b.position;
                    light.intensity=b.rule->light.intensity*t*t*(3-2*t);
                }
                lights.push_back(light);
            }
            continue;
        }
        if (match.rule->followEmitter && (follow || match.rule->lot==7516)) {
            if (match.weight<0) continue;
            float seconds=match.rule->followSmoothing;
            if (seconds>0) {
                auto old=std::find_if(previous.begin(),previous.end(),[&](const Sample& s) {
                    return s.rule==match.rule && s.object==match.object;
                });
                if (old!=previous.end())
                    match.weight=std::lerp(old->weight,match.weight,-std::expm1(-dt/seconds));
                current.push_back({match.rule,match.object,match.weight});
            }
            if (match.weight<=0) continue;
            light.intensity*=match.weight;
        }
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
