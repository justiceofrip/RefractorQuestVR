#pragma once
#include <algorithm>
#include <array>
#include <cmath>

// BF2OpenAL's Generic Software stereo device places a 3D mono source using
// its normalized listener-space X component. Other voices use direct balance.
inline std::array<float,2> dryStereoGains(float pan,bool spatialMono) {
    pan=std::clamp(pan,-1.f,1.f);
    if(spatialMono){
        const float rightPower=.5f*(1.f+pan);
        return {std::sqrt(1.f-rightPower),std::sqrt(rightPower)};
    }
    return {1.f-std::max(0.f,pan),1.f+std::min(0.f,pan)};
}
