#pragma once
#include "../tools/lot_probe/bindings.h"
#include <array>
#include <filesystem>
#include <string>
#include <vector>
#include <set>
#include <unordered_map>

namespace lu {
using XYZ=std::array<float,3>;
struct PointLight {
    XYZ position{},color{};
    float intensity=1, range=12, radius=.5f, drawDistance=0;
    float cameraFade(const XYZ& viewPosition) const;
    bool unlit=false;
};
struct Attachment {
    int lot{};
    std::string name;
    PointLight light;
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
    std::vector<PointLight> resolve(lot::VisitTransforms);
    std::string describe(int) const;
};
struct PointSettings {
    LightCatalog* catalog=nullptr;
    bool enabled=false;
    unsigned debug=0;
    bool active() const { return enabled || debug; }
};
lot::VisitTransforms transformProvider();
}
