#include "car_engine_sound.h"
#include "stock_random.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr float tick = 1.f / 30.f;
constexpr float magnitudeThreshold = .0001f;

float smoothRpm(float previous, float target, float& velocity) {
    if (std::abs(target - previous) <= .001f) {
        velocity = 0.f;
        return target;
    }
    constexpr float omega = 2.f / .1f;
    // The PC decay uses the unrounded quotient; its spring multiplies by stored omega.
    constexpr double x = (2. / .1f) * tick;
    constexpr double decay = 1. / (1. + x * (1. + x * (.48f + .235f * x)));
    double difference = double(previous) - target;
    if (std::abs(difference) <= magnitudeThreshold) difference = 0.;
    const double change = (velocity + omega * difference) * tick;
    velocity = float((velocity - omega * change) * decay);
    if (std::abs(velocity) <= magnitudeThreshold) velocity = 0.f;
    return float(target + (difference + change) * decay);
}
}

float CarSoundRandom::next() {
    return stockRandomUnit(state);
}

CarEngineSoundLevels CarEngineSoundControl::advance(const CarEngineSoundInput& input, CarSoundRandom& random) {
    const float baseRpm = std::abs(std::clamp(input.normalizedRpm, -1.f, 1.f));
    // The unloaded mix subtracts the extended sum before the next tick reads the stored load.
    const double nextLoad = double(load) + std::clamp((input.inputActive ? input.clutch : 0.f) - load, -.2f, .2f);
    load = float(nextLoad);
    if (input.inputActive && input.clutch != 0.f) {
        if (ticksUntilWheelSample <= 0) {
            const float strength = float(.06f * (double(.1f) * 10 * (6.5 / (1. + 5. * baseRpm))));
            const float lower = -.3f * strength;
            wheelFluctuation = float(lower + random.next() * (double(strength) - lower));
            ticksUntilWheelSample = int(random.next() * (2. + std::abs(input.speed) * double(tick) * 23.));
            if (input.ownerId < 0 && input.ownerId != -2) wheelFluctuation += .3f;
        }
    } else {
        wheelFluctuation = 0.f;
    }
    if (ticksUntilWheelSample > -1) --ticksUntilWheelSample;

    // Both reverse and first use acoustic gear one. The original gear cue fires
    // when the *audible* gear changes, including the first powered tick.
    const int gear = std::max(1, input.gear);
    const bool shifted = previousGear != gear;
    const bool downshifted = previousGear > gear;
    previousGear = gear;
    shiftTimeRemaining = shifted ? .7f : shiftTimeRemaining - tick;
    double oscillation = 0.;
    if (shiftTimeRemaining >= 0.f) {
        const float intensity = float((.05f + (double(.01f) - .05f) * gear) *
            shiftTimeRemaining * (downshifted ? .5 : double(input.inputActive)));
        const double phase = std::fmod(input.clockSeconds, 6.2831854820251465);
        oscillation = intensity * std::sin(phase * (80. + (35. - 80.) * gear) * .85f);
    }
    smoothedRpm = smoothRpm(smoothedRpm, float(oscillation + wheelFluctuation + baseRpm), smoothingVelocity);
    float curve = std::clamp(smoothedRpm * .9090908765792847f, 0.f, 1.f);
    if (std::abs(curve) <= magnitudeThreshold) curve = 0.f;
    return {curve, std::clamp(float(1. - nextLoad), 0.f, 1.f), std::clamp(load, 0.f, 1.f), shifted};
}
