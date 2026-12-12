#pragma once
#include "driver_rig.h"
#include "ground_driver_input.h"

inline CleanVR::Mat driverPoseMatrix(const obf2::Mat4& mesh){
    // BF2 VR uses row vectors. The portable mesh uses column-major storage.
    CleanVR::Mat pose{};
    for(int row=0;row<4;++row)std::copy_n(mesh.m+4*row,4,pose.m[row]);
    return pose;
}

inline GroundDriverWheel driverWheelGeometry(const DriverRig& rig,float wheelDegrees){
    GroundDriverWheel result;
    const auto steering=driverPoseMatrix(rig.wheel);
    const int axis=rig.inputAxis==0?1:rig.inputAxis==1?0:2;
    result.center=CleanVR::Position(steering);
    result.axis=CleanVR::Row(steering,axis);
    result.zero=CleanVR::Row(steering,(axis+1)%3);
    result.lockRadians=rig.signedLockDegrees*.01745329252f;
    result.horn=rig.horn&&!rig.aimedSeat;
    for(int h=0;h<2;++h)result.contact[h]=CleanVR::Position(driverPoseMatrix(rig.handInHull(h,wheelDegrees)));
    return result;
}
