#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

// A wheeled PlayerControlObject compares its first two WheelEffectBundle contacts.
// Selection uses the raw surface cell even when both cells share a sound template.
struct CarGroundSoundControl {
    float level=0;
    int source=-1, surface=-1;
    int waitTicks=0;
    bool dirty=false, playing=false;

    struct Output {
        float level;
        int source, surface;
        bool bind, playing;
    };

    Output advance(int effectMaterial,int firstSurface,int secondSurface,float observedSpeed) {
        const int contact=firstSurface>0 ? firstSurface : secondSurface;
        if(contact>=0 && (source!=effectMaterial || surface!=contact)) {
            source=effectMaterial;
            surface=contact;
            dirty=true;
        }
        const float target=contact>=0 ? std::clamp((observedSpeed-.1f)*(1.f/30.f),0.f,1.f) : 0.f;
        const float difference=target-level;
        if(std::abs(difference)>=.00001f) {
            level=float(double(level)+double(difference)*.08f);
            if(std::abs(level)<.0001f) level=0;
        }
        bool bind=false;
        if(waitTicks) {
            --waitTicks;
        } else if(level>std::numeric_limits<float>::epsilon() && dirty) {
            dirty=false;
            bind=true;
            waitTicks=20;
            playing=true;
        } else {
            playing=level>std::numeric_limits<float>::epsilon();
        }
        return {level,source,surface,bind,playing};
    }
};
