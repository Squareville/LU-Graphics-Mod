#pragma once
#include "../shared/bindings.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>

namespace lu {
using XYZ=std::array<float,3>;
enum class LightType { point, spot, area };
struct LocalLight {
    XYZ position{},color{};
    float intensity=1, range=12, radius=.5f, drawDistance=0;
    float cameraFade(const XYZ& viewPosition) const;
    LightType type=LightType::point;
    bool unlit=false,twoSided=false,affectTerrain=true;
    XYZ up{0,1,0};
    float width=0,height=0;
    XYZ direction{0,0,1};
    float innerAngle=30,outerAngle=50;
    float innerCos=0,outerCos=0;
    // Support along a unit vector with the given cosine to the beam.
    float extent(float cosine) const;
};
struct Attachment {
    int lot{};
    std::string name;
    LocalLight light;
    bool followEmitter=false;
    float followSmoothing=0;
    float burstDuration=0,burstDelay=0,travelIntensity=0;
};
struct Emitter {
    std::string name,bone;
    float matrix[16]{};
};
struct LightCatalog {
    std::filesystem::path directory;
    std::unordered_map<int,std::vector<Emitter>> emitters;
    std::unordered_map<int,std::vector<Attachment>> rules;
    std::set<std::string> warnings;
    void warn(const std::string&);
    bool load(const wchar_t*);
    bool reload();
    // Resolve authored attachments into world space. The render pass applies the camera transform.
    using Clock=std::chrono::steady_clock;
    std::vector<LocalLight> resolve(lot::VisitTransforms,lot::VisitLights=nullptr,Clock::time_point now=Clock::now());
    std::string describe(int) const;
private:
    struct Sample { const Attachment* rule; uint64_t object; float weight; };
    std::vector<Sample> current,previous;
    struct Burst { const Attachment* rule; uint64_t object; Clock::time_point start; XYZ position,origin; bool travel; };
    std::vector<Burst> bursts,priorBursts;
    bool needsLive=false;
    Clock::time_point lastSample{};
};
struct LightSettings {
    LightCatalog* catalog=nullptr;
    bool enabled=false;
};
lot::VisitTransforms transformProvider();
lot::VisitLights lightProvider();
}
