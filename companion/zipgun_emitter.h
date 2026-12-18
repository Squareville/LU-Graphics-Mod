#pragma once
#include "knight_emitter.h"
#include <algorithm>
#include <vector>

namespace zipgun {
// Only the opening of ripple_gun_blast. The downward variant uses 11,12.
inline bool opening(const knight::Emitter& e) {
    if (!(e.frame>=0 && e.frame<=1) || !(e.flags&0x10) || (e.flags&3) || !e.timeline) return false;
    auto& t=*e.timeline;
    if (t.flags || t.fps!=60 || t.count!=5 || !t.keys) return false;
    constexpr unsigned frames[]={0,1,8,9,119};
    for (unsigned i=0;i<t.count;++i) {
        auto k=t.keys[i];
        if (!k || k->frame!=frames[i] || !(std::abs(k->rate-173.73869f)<.0001f)) return false;
    }
    return true;
}

// hex_shield_emission has two constant-rate layers on loc_ranged1.
// Count only layers belonging to the same live effect on this item.
struct Shield {
    const void* node=nullptr;
    uint64_t effect=0;
    unsigned layers=0;
    void observe(const knight::Effect& fx,const knight::Emitter& e) {
        if (!node || fx.node!=node || !fx.id || (e.flags&3) || e.rate!=5.f) return;
        if (!effect) effect=fx.id;
        if (effect==fx.id) ++layers;
    }
    bool active() const { return layers==2; }
};

struct Actor {
    const void* root;
    float x,y,z;
    uint64_t item=0;
    bool ambiguous=false;
    void attach(uint64_t id) {
        if (item) ambiguous=true;
        item=id;
    }
};

// The detached effect starts at character origin. Include non-wearers
// because other gear shares it.
struct Events {
    std::vector<uint64_t> previous,current;
    void begin() { previous.swap(current); current.clear(); }
    uint64_t trigger(uint64_t id,const knight::Emitter& e,const std::vector<Actor>& actors) {
        if (!id || !opening(e) || std::find(current.begin(),current.end(),id)!=current.end()) return 0;
        current.push_back(id);
        if (std::find(previous.begin(),previous.end(),id)!=previous.end()) return 0;
        const Actor* owner=nullptr;
        for (auto& a:actors) {
            float x=a.x-e.position[0],y=a.y-e.position[1],z=a.z-e.position[2];
            // Largest observed moving-character offset at spawn was 0.407.
            if (x*x+y*y+z*z<=.5f*.5f) {
                if (owner) return 0;
                owner=&a;
            }
        }
        return owner && !owner->ambiguous ? owner->item : 0;
    }
};
}
