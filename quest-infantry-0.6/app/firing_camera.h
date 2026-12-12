#pragma once
#include "pcvr/FiringCameraShake.h"
#include "vr_pose_xr.h"

class HandheldFiringCamera {
    CleanVR::FiringShake::Motion motion;
    std::uintptr_t previousItem=0;
    std::uint64_t previousOrigin=0,previousTick=0;
public:
    // Called once per stereo pair after simulation. A zero item means there
    // is no tracked, live, on-foot weapon in control of this view.
    CleanVR::FiringShake::Kick sample(std::uintptr_t item,std::uint64_t origin,std::uint64_t tick,
                                      bool projectileCreated,float percent){
        if(!item||!tick||!std::isfinite(percent)||percent<=0){
            if(previousItem){motion={};previousItem=0;}return {};
        }
        if(item!=previousItem||origin!=previousOrigin||tick<previousTick||tick-previousTick>150)motion={};
        previousItem=item;previousOrigin=origin;previousTick=tick;
        if(projectileCreated)motion.Observe(item,tick,false);
        return motion.Sample(tick,percent);
    }
};

struct FiringEyeView {
    XrPosef eye;
    XrMatrix4x4f scene,hud;
};
inline FiringEyeView firingEyeView(const XrPosef& trackedEye,const XrPosef& head,const XrMatrix4x4f& projection,
                                   CleanVR::FiringShake::Kick kick){
    auto project=[&](const XrPosef& pose){
        XrMatrix4x4f model,view,vp;const XrVector3f unit{1,1,1};
        XrMatrix4x4f_CreateTranslationRotationScale(&model,&pose.position,&pose.orientation,&unit);
        XrMatrix4x4f_InvertRigidBody(&view,&model);XrMatrix4x4f_Multiply(&vp,&projection,&view);return vp;
    };
    const auto hud=project(trackedEye);
    if(kick.pitch==0&&kick.yaw==0)return {trackedEye,hud,hud};
    const auto eye=openXrPose(CleanVR::FiringShake::Apply(bf2Pose(trackedEye),bf2Pose(head),kick));
    return {eye,project(eye),hud};
}
