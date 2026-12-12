#pragma once
#include <cmath>

// PCVR arms each control after a release and uses separate press and release thresholds.
struct GameplayAnalog {
    bool armed=false, down=false;

    bool sample(float value,float press,float release) {
        if(value<release)armed=true;
        down=armed && std::isfinite(value) && value>(down?release:press);
        return down;
    }
};

struct GameplayAnalogButtons {
    GameplayAnalog leftTrigger, rightTrigger, rightGrip;

    void update(float left,float right,float squeeze) {
        leftTrigger.sample(left,.55f,.40f);
        rightTrigger.sample(right,.55f,.40f);
        rightGrip.sample(squeeze,.65f,.45f);
    }
};
