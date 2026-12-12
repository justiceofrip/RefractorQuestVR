#pragma once
#include "obf2/core/math.h"
#include <cstdint>
#include <string>

// A live BF2 vehicle or projectile effect attachment. The transform maps its BF2 local
// axes into the map renderer's coordinates. Age uses the world's simulation clock.
struct VehicleSpritePose {
 std::uint64_t serial=0;
 std::string bundle;
 obf2::Mat4 renderTransform=obf2::Mat4::identity();
 float ageSeconds=0;
};
using VehicleCountermeasurePose=VehicleSpritePose;
