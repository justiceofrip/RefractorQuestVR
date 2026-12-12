#pragma once
#include <cstddef>
#include <string>
#include "obf2/core/math.h"
#include "driver_rig.h"
#include "track_uv_motion.h"

// A live object belongs to a specific placement in the original gameplay layer.
struct RoundAsset {
    std::size_t spawner;
    int controlPoint, team;
    std::string templateName;
    obf2::Vec3f position, rotation;
    std::optional<DriverRig> driver;
    float steeringWheelDegrees=0;
    std::optional<questmap::TrackUvPalette> trackUvs;
    obf2::Mat4 transform() const {
        return obf2::translation(position)*obf2::rotationYawPitchRoll(rotation.x,rotation.y,rotation.z);
    }
};
