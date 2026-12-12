#pragma once
#include "pcvr/VrPoseMath.h"
#include <openxr/openxr.h>
#include <xr_linear.h>

inline CleanVR::Mat bf2Pose(const XrPosef& pose){
    const auto& p=pose.position;const auto& q=pose.orientation;
    return CleanVR::FromOpenXR({p.x,p.y,p.z},{q.x,q.y,q.z,q.w});
}
inline XrPosef openXrPose(const CleanVR::Mat& native){
    // Mirror Z on both sides when converting BF2 row vectors to OpenXR.
    XrMatrix4x4f basis;
    for(int r=0;r<4;++r)for(int c=0;c<4;++c)
        basis.m[4*r+c]=((r==2)!=(c==2)?-1.f:1.f)*native.m[r][c];
    XrPosef result;XrMatrix4x4f_GetRotation(&result.orientation,&basis);
    result.position={basis.m[12],basis.m[13],basis.m[14]};return result;
}

inline XrPosef standingWorldPose(const XrPosef& tracked,const XrPosef& body,
                                 const XrVector3f& calibration,float standingHeight){
    XrPosef local=tracked;
    local.position.x-=calibration.x;
    local.position.y+=standingHeight-calibration.y;
    local.position.z-=calibration.z;
    XrPosef world;
    XrPosef_Multiply(&world,&body,&local);
    return world;
}
