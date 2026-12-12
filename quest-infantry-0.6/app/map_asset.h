#pragma once
#include <array>
#include <cstdint>
#include "obf2/core/math.h"
#include "particle_template.h"
#include "obf2/mesh/bf2_mesh.h"

// The map header and records are shared by the Windows importer and ARM64 renderer.
// Texture indices use -1 for channels absent in the original BF2 material.
namespace questmap {
enum Surface : int32_t { Static, Terrain, Road, Water, Sky, Leaf, FarTerrain };
struct Layer { int32_t texture=-1, triplanar=0; float tiling[4]{}; };
struct Environment {
 obf2::Vec3f sun,sky,specular,direction,point,treeSun,treeAmbient,terrainSun,terrainSky,water;
 float farTiling[4]{},lowTop=0,skyRotation=0,patchWidth=0;
 int32_t lowTexture=-1;
 Layer materials[6]{};
};
enum MaterialBlend : int32_t { Opaque, AlphaBlend, AdditiveGlow };
struct Range {
 uint32_t first=0,count=0;
 int32_t mode=Static,cutout=0,blend=0,normalUV=0;
 std::array<int32_t,7> texture{{-1,-1,-1,-1,-1,-1,-1}};
};
struct Instance {
 // The closest available LOD is repeated for objects that ship with fewer.
 int32_t meshes[3]{-1,-1,-1};
 int32_t lightmap=-1;
 obf2::Mat4 matrix=obf2::Mat4::identity();
 float atlas[4]{},roadMix=1;
};
// Separately authored Rotor objects have distinct solid and blurred sub-geometries.
struct RotorModels {
 obf2::Mat4 local;
 std::array<std::array<int32_t,3>,2> meshes{};
 int32_t axle=0;
 float changeLodAt=0, tolerance=0, solidSpeed=0, blurSpeed=0;
 float engineRollLimit=0, engineRollAcceleration=0, engineTorque=0, engineDifferential=0;
};
static_assert(sizeof(RotorModels)==124);
// Index spans in bundled aircraft meshes, with the original child geometry ID.
struct WingSpan {int32_t model,material,part;uint32_t first,count;};
static_assert(sizeof(WingSpan)==20);
static_assert(sizeof(obf2::mesh::Vertex)==80 && sizeof(Range)==52 && sizeof(Instance)==100);
}
