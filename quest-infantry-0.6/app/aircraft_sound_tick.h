#pragma once
#include "obf2/core/math.h"
#include <cstddef>
#include <optional>
#include <string_view>

struct AircraftSoundTick {
    std::size_t spawner;
    std::string_view vehicle, engine;
    obf2::Mat4 hull, enginePose;
    obf2::Vec3f velocity;
    float rpm;
    bool powered;
    std::optional<float> bladeRadians{};
};
using AircraftSoundObserver=void(*)(void*,const AircraftSoundTick&);
