#pragma once
#include "obf2/core/math.h"
#include <cstddef>

struct CarGroundRecording;
struct GroundSoundTick {
    const CarGroundRecording* recording=nullptr;
    float level=0;
};
struct GroundEngineTelemetry {
    bool powered, inputActive;
    float signedRpm, clutch;
    int gear;
};

enum class GroundDriveSources { Occupied, All };
// One fixed simulation tick. Each source keeps its own elapsed audio state.
struct GroundDriveAudioTick {
    size_t spawner;
    GroundEngineTelemetry engine;
    obf2::Vec3f velocity;
    double simulationSeconds;
    std::size_t assetIndex=0;
    GroundSoundTick ground{};
};
using GroundDriveObserver = void (*)(void*,const GroundDriveAudioTick&);
