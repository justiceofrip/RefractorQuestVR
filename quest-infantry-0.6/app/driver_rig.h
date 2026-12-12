#pragma once
#include "obf2/core/math.h"
#include "aircraft_optics.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obf2::game { class Registry; }

// All transforms are relative to the vehicle hull, except the hands, which
// are authored relative to the rotating wheel.
struct DriverRig {
    struct Entry { obf2::Mat4 pose; float radius; };
    std::string wheelName;
    obf2::Mat4 wheel;
    std::array<obf2::Mat4,2> hands;
    int inputAxis = -1;  // BF2 yaw, pitch, roll
    int wheelPart = -1;
    std::array<float,2> wheelRegulator{};
    float signedLockDegrees = 0;
    float maxSpeed = 0;
    std::optional<float> minRotation, maxRotation, acceleration;
    std::optional<bool> automaticReset;
    bool horn = false;
    bool aircraft = false;
    bool aimedSeat = false;
    bool pitchOnlyAim = false;
    bool landLookSeat = false;
    struct SeatExit {
        obf2::Mat4 seatInHull = obf2::Mat4::identity();
        std::optional<obf2::Vec3f> primary, alternate;
        obf2::Vec3f rotation{};
        bool restricted = false, disabled = false;
        std::optional<obf2::Vec3f> candidate(const SeatExit& root, const obf2::Mat4& hull, int index) const;
        float heading(const obf2::Mat4& hull) const;
    };
    std::optional<obf2::Mat4> camera;
    struct CockpitMesh {
        int geometry = 0, lod = 0;
        bool operator==(const CockpitMesh&) const = default;
    } cockpit;
    SeatExit exit;
    std::vector<Entry> entries;
    struct MountedItem { std::string name; int itemIndex; std::string input,projectile,targetSystem; };
    std::vector<MountedItem> items;
    struct CrewPosition {
        std::string name;
        std::optional<obf2::Mat4> camera;
        SeatExit exit;
        std::vector<MountedItem> items;
        std::optional<obf2::Mat4> soldierAnchor;
        bool usesDriverCockpit = false;
        bool aimedSeat = false;
        bool pitchOnlyAim = false;
        std::optional<AircraftOptics> optics;
        bool landLookSeat = false;
        std::optional<obf2::Mat4> eye(float seatedEyeOffset)const{
            if(camera)return camera;
            if(soldierAnchor)return *soldierAnchor*obf2::translation({0,seatedEyeOffset,0});
            return std::nullopt;
        }
    };
    std::vector<CrewPosition> passengers;

    obf2::Mat4 wheelRotation(float degrees) const {
        return obf2::rotationYawPitchRoll(inputAxis==0?degrees:0, inputAxis==1?degrees:0, inputAxis==2?degrees:0);
    }
    obf2::Mat4 handInHull(std::size_t hand, float wheelDegrees) const;
};

std::optional<DriverRig> loadDriverRig(const obf2::game::Registry&, std::string_view rootName);
