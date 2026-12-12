#pragma once
#include <algorithm>
#include <cmath>

// Horizontal offsets and resolved displacement use the renderer's world axes
// (+X right, -Z forward). A tracking metre is one game unit on standalone.
struct RoomStep {
    float forward=0, strafe=0;
    float directionX=0, directionZ=0, remaining=0;

    static RoomStep fromOffset(float x,float z,float radius,float heading,float speed) {
        RoomStep step;
        const float distance=std::hypot(x,z);
        if(!(distance>radius && distance<2.f) || speed<=0)return step;
        if(!std::isfinite(speed) || speed<.5f || speed>12.f)speed=3.f;
        step.remaining=distance-radius;
        step.directionX=x/distance;
        step.directionZ=z/distance;
        const float fraction=std::min(.7f,std::min(1.8f,step.remaining*5.f)/speed);
        const float s=std::sin(heading),c=std::cos(heading);
        // soldierMoveDirection takes the linear axes produced after the
        // original game's squared input response.
        step.forward=fraction*(-s*step.directionX-c*step.directionZ);
        step.strafe=fraction*(c*step.directionX-s*step.directionZ);
        return step;
    }

    float acceptedTravel(float dx,float dz) const {
        const float moved=std::hypot(dx,dz);
        if(!(remaining>0 && moved<.4f && dx*directionX+dz*directionZ>0))return 0;
        return std::min(1.f,remaining/std::max(moved,.00001f));
    }
};
