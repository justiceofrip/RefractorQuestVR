#pragma once
#include <vector>
#include <set>
#include "obf2/server/collision_objects.h"

struct TerrainMaterials {
    void load(obf2::FileSystem&,const obf2::level::Level&,const std::string& folder);
    int at(obf2::Vec3f point)const;
    std::set<int> ids()const;
private:
    std::vector<std::byte> cells;
    int stride=0,extent=0,scale=1;
    float half=0,spacingX=1,spacingZ=1;
};
struct ProjectileHit { float fraction=1; obf2::Vec3f point{},normal{}; bool hit=false; int material=-1; bool terrain=false; float penetration=-1.f; };
// Swept point queries against BF2 projectile collision layers and the original
// terrain triangles. This index is local; the upstream engine is unmodified.
class ProjectileWorld {
public:
    void build(obf2::server::CollisionLibrary&,const obf2::game::Registry&,
               const std::vector<obf2::level::StaticObject>&,const obf2::level::Level* terrain=nullptr,
               TerrainMaterials materials={},obf2::mesh::ColType layerType=obf2::mesh::ColType::Projectile);
    ProjectileHit trace(obf2::Vec3f from,obf2::Vec3f to) const;
    ProjectileHit trace(obf2::Vec3f from,obf2::Vec3f to,bool includeTerrain,bool frontFacesOnly=false) const;
    ProjectileHit traceDisplacement(obf2::Vec3f from,obf2::Vec3f displacement,bool includeTerrain,bool frontFacesOnly) const;
    size_t triangleCount()const{return triangles.size();}
private:
    static constexpr int staticSurface=-1, terrainSurface=-2;
    struct Triangle {obf2::Vec3f a,b,c;int surface=staticSurface,faceOrMaterial=-1;};
    struct VehicleFace {obf2::Vec3f a,b,c,normal;int material;};
    struct VehiclePart {obf2::Mat4 matrix;unsigned shape;};
    std::vector<std::vector<VehicleFace>> vehicleShapes;
    std::vector<VehiclePart> vehicleParts;
    TerrainMaterials ground;
    struct Node {obf2::Vec3f lo,hi;int start=0,count=0,left=-1,right=-1;};
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;
    int split(int first,int count);
};
