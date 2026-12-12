#pragma once
#include <functional>
#include <vector>
#include "obf2/core/math.h"

// Local, bounded navigation over the loaded collision scene. This is not a
// reader for BF2's AI mesh. Every node, edge and runtime step uses clearance.
class Navigation {
public:
    using Ground = std::function<bool(obf2::Vec3f,obf2::Vec3f&)>;
    using Passage = std::function<bool(obf2::Vec3f,obf2::Vec3f)>;
    void build(obf2::Vec3f center,float extent,float spacing,Ground ground,Passage passage);
    void buildRegion(obf2::Vec3f low,obf2::Vec3f high,float spacing,Ground ground,Passage passage);
    std::vector<obf2::Vec3f> route(obf2::Vec3f from,obf2::Vec3f to) const;
    bool step(obf2::Vec3f from,obf2::Vec3f wanted,obf2::Vec3f& result) const;
    std::vector<obf2::Vec3f> spawnSites(obf2::Vec3f player,unsigned count,unsigned wave) const;
    size_t validCount() const;
private:
    struct Node {obf2::Vec3f point{};bool valid=false;unsigned links=0;};
    std::vector<Node> nodes;
    Ground ground;
    Passage passage;
    obf2::Vec3f origin{};
    float cell=1.5f;
    int size=0,rows=0;
    int nearest(obf2::Vec3f p,float limit) const;
};
