#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>

// Read-only 1.10.64 particle views for equipped lights.
// Never retain a scene pointer across visits.
namespace knight {
struct Key {
    unsigned frame;
    char reserved[0xcc];
    float rate;
};
struct Timeline {
    char reserved[0x20];
    unsigned flags;
    float fps;
    unsigned count;
    const Key* const* keys;
};
struct Emitter {
    char reserved[0x27];
    unsigned char flags;
    char gap[0x60-0x28];
    float position[3];
    char padding[0xcc-0x6c];
    float rate;
    char tail[0x1d0-0xd0];
    const Timeline* timeline;
    unsigned first,second;
    float duration,weight,frame;
};
template<class T> struct Link {
    const Link* next;
    const Link* previous;
    const T* value;
};
struct Effect {
    const void* node;
    unsigned reserved;
    uint64_t id;
    unsigned flags;
    Link<Emitter> emitters;
};
struct Group {
    unsigned color;
    const Group *parent,*left,*right;
    unsigned key;
    Link<Effect> effects;
};
struct System {
    char reserved[0x3c];
    Group groups;
};
static_assert(offsetof(Emitter,position)==0x60);
static_assert(sizeof(void*)==4 && offsetof(System,groups)==0x3c && offsetof(Group,effects)==0x14);
static_assert(offsetof(Effect,id)==8 && offsetof(Effect,emitters)==0x14);
static_assert(offsetof(Emitter,frame)==0x1e4 && offsetof(Emitter,rate)==0xcc);
static_assert(offsetof(Timeline,keys)==0x2c && offsetof(Key,rate)==0xd0);

// Both layers have six keys. Identify them independently of owner or list order.
struct Curve {
    unsigned frames[6];
    float rates[6];
    float at(float frame) const {
        for (int i=1;i<6;++i) if (frame<=frames[i]) {
            float t=(frame-frames[i-1])/(frames[i]-frames[i-1]);
            return rates[i-1]+t*(rates[i]-rates[i-1]);
        }
        return rates[5];
    }
};
inline constexpr Curve curve={{0,357,359,479,489,524},{1.41414f,1.41414f,5.55556f,5.50505f,0,0}};
// A stopped instance can retain a near-peak rate and the same flags as a
// playing instance. Require progression, then tolerate repeated render frames.
struct Playback {
    uint64_t object=0,effect=0,changed=0;
    float frame=-1;
    bool playing=false;

    float update(uint64_t sword,uint64_t id,float current,float rate,uint64_t now) {
        if (!(current>=0 && current<=curve.frames[5]) ||
            !(std::abs(rate-curve.at(current))<.0001f)) {
            *this={};
            return 0;
        }
        if (object!=sword || effect!=id || frame<0) {
            *this={sword,id,now,current,false};
            return 0;
        }
        if (current!=frame) {
            playing=current>frame || (frame>=curve.frames[4] && current<curve.frames[1]);
            frame=current;
            changed=now;
        } else if (now-changed>=250) playing=false;
        if (!playing || rate<=0) return 0;
        return rate>=curve.rates[2] ? 1.f : rate/curve.rates[2];
    }
};

inline bool primary(const Emitter& e) {
    if (!(e.flags&0x10) || (e.flags&3) || !e.timeline) return false;
    const auto& t=*e.timeline;
    if (t.count!=6 || t.fps!=60 || !(t.flags&0x800) || !t.keys) return false;
    for (int j=0;j<6;++j) {
        auto k=t.keys[j];
        if (!k || k->frame!=curve.frames[j] ||
            !(std::abs(k->rate-curve.rates[j])<.0001f)) return false;
    }
    return true;
}

// The particle system's group tree and both lists have inline sentinels.
// Bound all traversal, including a damaged tree or a non-terminating list.
template<class Report>
bool walk(const Group* group,unsigned depth,unsigned& budget,Report& report) {
    if (!group) return true;
    if (!budget || depth>=64) return false;
    --budget;
    for (auto p=group->effects.next;p!=&group->effects;p=p->next) {
        if (!budget || !p || !p->value) return false;
        --budget;
        const auto& effect=*p->value;
        for (auto q=effect.emitters.next;q!=&effect.emitters;q=q->next) {
            if (!budget || !q || !q->value) return false;
            --budget;
            report(effect,*q->value);
        }
    }
    return walk(group->left,depth+1,budget,report) && walk(group->right,depth+1,budget,report);
}
}
