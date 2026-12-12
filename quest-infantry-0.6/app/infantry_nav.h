#pragma once
#include "obf2/core/math.h"
#include "obf2/vfs/filesystem.h"
#include "obf2/level/gameplay.h"
#include "obf2/level/level.h"
#include "obf2/game/object_template.h"
#include "obf2/server/collision_world.h"
#include "obf2/server/physics.h"
#include "objective.h"
#include <array>
#include <vector>
#include <map>

// Route on the original walkable triangles from Karkand's Infantry.vbf.
class InfantryNav {
public:
    void load(obf2::FileSystem& files,const obf2::level::GameplayObjects& gameplay,const std::string& levelName,
              const std::vector<obf2::level::StaticObject>& objects,const obf2::game::Registry& registry,
              const obf2::server::CollisionWorld& collision,const RoundRules& settings,
              const obf2::level::Level& terrain,const obf2::server::PhysicsConstants& body);
    std::vector<obf2::Vec3f> route(obf2::Vec3f from,int objective) const;
    std::vector<obf2::Vec3f> routeTo(obf2::Vec3f from,obf2::Vec3f to,float maximumLength) const;
    size_t triangles()const{return faces.size();}
private:
    struct Face {
        std::array<unsigned,3> vertices;
        std::array<int,3> neighbour{-1,-1,-1};
        obf2::Vec3f center;
    };
    struct Field {int id;obf2::Vec3f endpoint;std::vector<int> exitEdge;std::vector<obf2::Vec3f> captureApproach;};
    std::vector<obf2::Vec3f> vertices;
    std::vector<Face> faces;
    std::vector<Field> fields,clearFields;
    std::map<std::pair<int,int>,std::vector<int>> spatial;
    void indexFaces();
    int nearest(obf2::Vec3f position,obf2::Vec3f& onMesh)const;
};
