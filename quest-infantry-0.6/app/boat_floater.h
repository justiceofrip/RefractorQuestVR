#pragma once
#include <algorithm>

struct BoatFloater {
    float hullHeight = 1.f;
    float minimumLift = 10.f;
    float maximumLift = 10.f;

    // Returns false when the stock float is fully above water.
    bool acceleration(float height, float waterHeight, float verticalSpeed,
                      float gravity, float hullWidth, float hullLength, float drag, float mass,
                      float& result) const {
        const float immersion = float((double(height)-hullHeight-waterHeight)/hullHeight);
        if (immersion >= 0.f) {
            result = 0.f;
            return false;
        }
        const float weight = std::clamp(float(-double(immersion)*hullHeight), 0.f, 1.f);
        const float depth = std::max(immersion, -1.f);
        const double lift = (1.-weight)*minimumLift + double(weight)*maximumLift;
        const float base = float(lift*gravity*depth*0.101833f);
        const float slope = float(double(depth)*25.+1.-depth);
        const float area = hullWidth*hullLength;
        const float dragArea = float(double(drag)*slope*area*10.);
        const float damping = std::clamp(dragArea/mass, -2.f, 2.f);
        result = float(double(damping)*verticalSpeed+base);
        return true;
    }
};
