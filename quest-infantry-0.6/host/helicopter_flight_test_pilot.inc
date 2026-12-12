// Feedback pilot for the host replay. The physics only receives ordinary 30 Hz player controls.
struct HelicopterFlightTestInput {
    float throttle,yaw,pitch,roll,height;
    AircraftStickFrame stick;
};

struct HelicopterFlightTestPilot {
    obf2::Vec3f startPosition,initialForward,initialRight;
    float start,verticalGain;
    HelicopterFlightTestPilot(const AircraftBody& body,float parkedHeight,float gain=2.8f)
        : startPosition(body.position), initialForward(obf2::transformDirection(body.orientation,{0,0,1})),
          initialRight(obf2::transformDirection(body.orientation,{1,0,0})), start(parkedHeight), verticalGain(gain) {}

    HelicopterFlightTestInput operator()(const AircraftBody& body,const HelicopterMotor& m,
                                         float densityZeroHeight,int tick) const {
        const float target=tick<700?4.f:std::max(-.25f,4.f-(tick-700)*.008f);
        const float height=body.position.y-start;
        const float desiredVy=std::clamp((target-height)*.9f,-.75f,1.2f);
        float desiredAcc=14.73f+body.velocity.y*1.5f+(desiredVy-body.velocity.y)*verticalGain;
        const float prop=(m.rpm*std::abs(m.rpm)+.1f*std::abs(m.rpm))*(3.5f*m.drive.differential/.94f);
        const float targetBlade=desiredAcc/std::max(1.f,prop*(1.f-body.position.y/densityZeroHeight));
        const float throttle=tick>=1250?0.f:(m.blade<targetBlade?1.f:0.f);
        const auto offset=body.position-startPosition;
        const auto& rot=body.orientation;
        const auto right=obf2::transformDirection(rot,{1,0,0});
        const auto forward=obf2::transformDirection(rot,{0,0,1});
        constexpr float deg=57.295779513f;
        const float pitch=deg*std::asin(std::clamp(-rot.m[9],-1.f,1.f));
        const float roll=deg*std::atan2(rot.m[1],rot.m[5]);
        const float targetPitch=std::clamp(-4.f-obf2::dot(offset,initialForward)*.42f-obf2::dot(body.velocity,initialForward)*1.6f,-12.f,8.f);
        const float targetRoll=std::clamp(obf2::dot(offset,initialRight)*.42f+obf2::dot(body.velocity,initialRight)*1.6f,-8.f,8.f);
        const float pitchDemand=(targetPitch-pitch)*.09f-obf2::dot(body.angularVelocity,right)*deg*.07f;
        const float rollDemand=(roll-targetRoll)*.16f+obf2::dot(body.angularVelocity,forward)*deg*.11f;
        // Synthesize normal r194 display-frame mouse input from this test pilot's demand.
        const auto stick=[](float demand){
            constexpr float countsPerUnit=1.f/(.03f*3.f);
            const float units=std::clamp(demand*countsPerUnit/10.f,-1.f,1.f);
            return std::abs(units)<.015f?0.f:std::copysign(.22f+.78f*std::abs(units),units);
        };
        AircraftStickFrame input{stick(rollDemand),stick(-pitchDemand),300};
        const float yawDemand=tick>=550 && tick<565?1.f:tick>=565 && tick<580?-1.f:0.f;
        if(tick>=1210)input={};
        return {throttle,yawDemand,pitch,roll,height,input};
    }
};
