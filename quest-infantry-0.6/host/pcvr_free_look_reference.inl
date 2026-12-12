Mat VehicleLookBase(const Mat& attached){
    Mat pitch=Identity();pitch.m[1][1]=pitch.m[2][2]=std::cos(vehicleLookPitch);
    pitch.m[1][2]=-std::sin(vehicleLookPitch);pitch.m[2][1]=std::sin(vehicleLookPitch);
    Mat out=Mul(Mul(pitch,Yaw(vehicleLookYaw)),attached);
    SetPosition(out,Position(attached));return out;
}
float Axis(float value){
    if(!std::isfinite(value))return 0;const float d=Config().turnDeadzone,m=std::abs(value);
    return m<=d?0.f:(std::min(m,1.f)-d)/(1-d)*(value<0?-1.f:1.f);
}
void update(float yawStep,float pitchStep){
vehicleLookYaw=std::remainder(vehicleLookYaw+std::fmax(-.175f,std::fmin(.175f,yawStep)),6.283185307f);
            vehicleLookPitch=std::fmax(-1.3962634f,std::fmin(1.3962634f,vehicleLookPitch+std::fmax(-.175f,std::fmin(.175f,pitchStep))));
            
}
Mat landAttachment(const Mat& native,const Mat& hull){
Mat vehicleLocal=Mul(native,Inverse(hull));
const Vec localPosition=Position(vehicleLocal);
            vehicleLocal=Mul(Level(native),Inverse(Level(hull)));
            SetPosition(vehicleLocal,localPosition);
return vehicleLocal;
}
float vehicleYawOffset{},vehiclePitchOffset{};
Mat VehicleHeading(const Mat& world){
    Mat pitch=Identity();pitch.m[1][1]=pitch.m[2][2]=std::cos(vehiclePitchOffset);
    pitch.m[1][2]=-std::sin(vehiclePitchOffset);pitch.m[2][1]=std::sin(vehiclePitchOffset);
    {
        // Gunner heading/stick offsets belong to the vehicle, not the world
        // horizon. The hull carries all three axes through loops and rolls;
        // the turret's measured rotation remains feedback, avoiding a loop.
        Mat attitude=world;SetPosition(attitude,{});
        return Mul(Mul(pitch,Yaw(vehicleYawOffset)),attitude);
    }
}
void centerMounted(const Mat& nativeLocal,const Mat& vehicleLocal,bool aimModeChanged){
vehicleYawOffset=std::atan2(vehicleLocal.m[2][0],vehicleLocal.m[2][2]);
        const Mat& pitchFrame=aimModeChanged?nativeLocal:vehicleLocal;
        vehiclePitchOffset=(false||aimModeChanged)?std::atan2(pitchFrame.m[2][1],std::hypot(pitchFrame.m[2][0],pitchFrame.m[2][2])):0;
        }
void moveMounted(bool allowYaw,float yawStep,float pitchStep){
if(allowYaw)vehicleYawOffset=std::remainder(vehicleYawOffset+std::fmax(-.175f,std::fmin(.175f,yawStep)),6.283185307f);
        vehiclePitchOffset=std::fmax(-1.3962634f,std::fmin(1.3962634f,vehiclePitchOffset+std::fmax(-.175f,std::fmin(.175f,pitchStep))));
        }
