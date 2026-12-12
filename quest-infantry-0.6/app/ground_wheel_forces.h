#pragma once
#include "aircraft_body.h"

inline void addGroundWheelForce(AircraftBodyForces& forces,obf2::Vec3f arm,obf2::Vec3f force,int prior){
    const float weight=1.f/(prior+1);
    auto& linear=forces.externalAcceleration;
    linear={float((double(linear.x)*prior+force.x)*weight),(linear.y*prior+force.y)*weight,
            (linear.z*prior+force.z)*weight};
    auto& angular=forces.externalAngularAcceleration;
    const double x=double(arm.y)*force.z-double(arm.z)*force.y;
    const double y=double(arm.z)*force.x-double(arm.x)*force.z;
    const double z=double(arm.x)*force.y-double(arm.y)*force.x;
    angular={float(double(angular.x)*prior+float(x))*weight,float(double(angular.y*prior)+y)*weight,
             float((double(angular.z*prior)+float(z))*weight)};
}
