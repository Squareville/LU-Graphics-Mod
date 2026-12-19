#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace lu {
enum class Rigid { other, smash, gear, texturedSmash, misc, vehicle, body, hair };
enum class Group { other, characters, smashables, vehicles, misc, include, exclude };
inline constexpr const char* groupNames[]{"Other","Characters","Smashables","Vehicles","Misc","Include","Exclude"};
struct Categories {
    bool characters=true, smashables=true, vehicles=true, misc=true;
    bool allows(Group g) const {
        switch (g) {
        case Group::characters: return characters;
        case Group::smashables: return smashables;
        case Group::vehicles: return vehicles;
        case Group::misc: return misc;
        case Group::include: return true;
        default: return false;
        }
    }
};

inline Rigid rigidRole(bool strip,unsigned vertices,unsigned primitives,bool hairMaterial=false) {
    if (vertices>65535 || primitives>65535) return Rigid::other;
    struct Entry { uint64_t key; Rigid kind; };
    static constexpr Entry shapes[]{
#include "generated/caster_signatures.inc"
    };
    const auto key=(uint64_t(strip)<<32)|(vertices<<16)|primitives;
    auto it=std::lower_bound(std::begin(shapes),std::end(shapes),key,
        [](const Entry& e,uint64_t k){return e.key<k;});
    if (it==std::end(shapes) || it->key!=key) return Rigid::other;
    if (it->kind==Rigid::hair) return hairMaterial ? Rigid::body : Rigid::other;
    return it->kind;
}

// Loose pieces share buffers and draw order changes as they tumble. Compare sets
// of exact world transforms per mesh, never camera-derived position estimates.
class BrickMotion {
    struct Pose {
        std::array<unsigned,2> shape;
        std::array<uint32_t,12> world;
        size_t index;
        bool moving=false;
        bool operator<(const Pose& b) const {
            return shape!=b.shape ? shape<b.shape : world<b.world;
        }
    };
    std::vector<Pose> previous,current;
public:
    void begin() { current.clear(); }
    void add(size_t index,unsigned vertices,unsigned triangles,const float* world) {
        Pose p{{vertices,triangles},{},index};
        std::memcpy(p.world.data(),world,sizeof(p.world));
        current.push_back(p);
    }
    template<class Mark> void finish(Mark mark) {
        std::sort(current.begin(),current.end());
        auto old=previous.begin();
        for (auto first=current.begin();first!=current.end();) {
            auto last=first;
            while (last!=current.end() && last->shape==first->shape) ++last;
            while (old!=previous.end() && old->shape<first->shape) ++old;
            auto stop=old;
            while (stop!=previous.end() && stop->shape==first->shape) ++stop;
            // Newly visible stationary pieces have no disappearing counterpart.
            bool lost=false;
            auto now=first;
            for (auto it=old;it!=stop;++it) {
                while (now!=last && *now<*it) ++now;
                if (now==last || *it<*now) lost=true;
                else { now->moving=it->moving; ++now; }
            }
            for (auto it=first;it!=last;++it) {
                if (lost && !std::binary_search(old,stop,*it)) it->moving=true;
                if (it->moving) mark(it->index);
            }
            old=stop;
            first=last;
        }
        current.swap(previous);
    }
};
}
