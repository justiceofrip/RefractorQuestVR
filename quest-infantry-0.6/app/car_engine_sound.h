#pragma once
#include <cstdint>

// Inputs to the retail newStyleAudio car controller at its 30 Hz simulation tick.
struct CarEngineSoundInput {
    float normalizedRpm, clutch, speed, clockSeconds;
    int gear, ownerId;
    bool inputActive;
};

struct CarEngineSoundLevels {
    float envelope, unloaded, loaded;
    bool playShift;
};

// PC shares this sequence with other cosmetic events. The caller owns its state.
struct CarSoundRandom {
    std::uint32_t state = 1973272912u;
    float next();
};

class CarEngineSoundControl {
public:
    CarEngineSoundLevels advance(const CarEngineSoundInput& input, CarSoundRandom& random);
private:
    float load = 0.f;
    int ticksUntilWheelSample = 0;
    float wheelFluctuation = 0.f;
    int previousGear = 0;
    float shiftTimeRemaining = 0.f;
    float smoothedRpm = 0.f;
    float smoothingVelocity = 0.f;
};
