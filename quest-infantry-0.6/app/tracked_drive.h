#pragma once
#include <algorithm>
#include <cmath>

struct TrackedEngineSettings {
    float differential, turnAcceleration, turnSpeed;
    float steeringAcceleration, throttleAcceleration;
};

struct TrackedEngineContact {
    float totalSurfaceResponse;
    int count;
    unsigned sides;
};

struct TrackedEngineState {
    float steering = 0, throttle = 0, rpm = 0;
    bool braking = false;

    // Stock tracked engines have symmetric +/-1 limits and automatic reset on both axes.
    static float approach(float previous, float input, float rate, float seconds) {
        const double step = double(rate) * seconds;
        return float(previous + std::clamp(double(input) - previous, -step, step));
    }

    void advance(const TrackedEngineSettings& settings, float yawInput, float pedal,
                 float feedback, const TrackedEngineContact& contact,
                 float vx, float vy, float vz, float yawVelocity, float seconds,
                 float& pendingYaw, bool powered = true) {
        steering = approach(steering, yawInput, settings.steeringAcceleration, seconds);
        throttle = approach(throttle, pedal, settings.throttleAcceleration, seconds);
        braking = (pedal < -0.1 && rpm > 0) || (pedal > 0.1 && rpm < 0);

        const double speed = std::sqrt(double(vx)*vx + double(vy)*vy + double(vz)*vz);
        const float feedbackScale = float(std::clamp(1.0 - speed/(settings.differential*.75f), 0.0, 1.0));
        const float adjustedFeedback = float(double(feedback) * feedbackScale);
        double output = (double(throttle) - adjustedFeedback - double(rpm)*.5) * .07f + rpm;

        if (std::abs(output) > .01f && (contact.sides & 3u) == 3u) {
            const double surface = double(contact.totalSurfaceResponse) / std::max(1, contact.count);
            const float limit = float(surface * settings.turnSpeed);
            if (std::abs(yawVelocity) < limit) {
                const float turn = float(double(contact.totalSurfaceResponse) * settings.turnAcceleration * steering / std::max(1, contact.count));
                pendingYaw += output < 0 ? -turn : turn;
                if (std::abs(pendingYaw) < 1.e-6f) pendingYaw = 0;
            }
            output = float(output);
        }
        rpm = powered && std::abs(output) >= .01f ? float(std::clamp(output, -1.0, double(1.2f))) : 0;
    }
};
