#include "ground_driver_pose.h"
#include "ground_steering_wheel.h"
#include <iomanip>
#include <iostream>
#include <string>

void replaySteeringWheel(const DriverRig& rig) {
    std::cout << std::setprecision(10);
    GroundSteeringWheelMotion motion;
    std::string name;
    int tick;
    float input, yaw, pitch, roll;
    obf2::Vec3f omega;
    while (std::cin >> name >> tick >> input >> omega.x >> omega.y >> omega.z >> yaw >> pitch >> roll) {
        if (tick == 0) motion = {};
        motion.advance(rig,input,1.f/30.f,obf2::rotationYawPitchRoll(yaw,pitch,roll),omega);
        const auto part = rig.wheel * rig.wheelRotation(motion.degrees);
        const auto wheel = driverWheelGeometry(rig,motion.degrees);
        std::cout << "WHEEL " << name << ' ' << tick << ' ' << motion.regulation << ' '
                  << motion.effectiveInput << ' ' << motion.degrees;
        for (float value:part.m) std::cout << ' ' << value;
        for (const auto& hand:wheel.contact) std::cout << ' ' << hand.x << ' ' << hand.y << ' ' << hand.z;
        std::cout << '\n';
    }
}
