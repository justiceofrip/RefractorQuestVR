#pragma once

#include <cmath>
#include <cstdint>
#include <set>
#include "pcvr/VrPoseMath.h"

// OpenXR announces an origin change before poses start using the new space.
// Multiple announcements can arrive between valid frames.
struct TrackingOriginChanges {
    std::set<std::int64_t> times;

    bool due(std::int64_t displayTime) const {
        return !times.empty() && *times.begin()<=displayTime;
    }
    void appliedThrough(std::int64_t displayTime) {
        times.erase(times.begin(),times.upper_bound(displayTime));
    }
};

// r194 uses one leveled physical tracking origin through seat changes.
// The native soldier can move that origin before the player boards.
struct SeatedTrackingReference {
    CleanVR::Mat pose=CleanVR::Identity();

    void recenter(const CleanVR::Mat& head) {
        pose=CleanVR::Level(head);
    }

    void advanceOnFoot(const CleanVR::Mat& head,bool followHeading,float snapRadians) {
        using namespace CleanVR;
        if(followHeading) {
            const auto relative=Mul(head,Inverse(pose));
            const auto forward=Row(relative,2);
            if(std::hypot(forward.x,forward.z)>.25f) {
                const float turn=std::atan2(forward.x,forward.z);
                if(std::abs(turn)>1.e-6f) {
                    const auto origin=Position(pose);
                    pose=Mul(pose,Yaw(turn));
                    SetPosition(pose,origin);
                }
            }
        }
        if(std::abs(snapRadians)>1.e-6f) {
            const auto pivot=Position(head);
            SetPosition(pose,Sub(pivot,Direction(Sub(pivot,Position(pose)),Yaw(-snapRadians))));
        }
    }

    void acceptedRoomTravel(CleanVR::Vec trackingDelta) {
        CleanVR::SetPosition(pose,CleanVR::Add(CleanVR::Position(pose),trackingDelta));
    }
};
