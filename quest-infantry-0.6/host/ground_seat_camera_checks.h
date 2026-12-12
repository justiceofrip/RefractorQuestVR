#pragma once
#include <string>

static CleanVR::Mat groundTestHull(int step){
    using namespace CleanVR;
    const float phase=.035f*float(step);
    auto pitch=Identity(),roll=Identity();
    const float p=.37f*std::cos(phase),r=.44f*std::cos(phase+.45f);
    pitch.m[1][1]=pitch.m[2][2]=std::cos(p);pitch.m[1][2]=-std::sin(p);pitch.m[2][1]=std::sin(p);
    roll.m[0][0]=roll.m[1][1]=std::cos(r);roll.m[0][1]=std::sin(r);roll.m[1][0]=-std::sin(r);
    auto hull=Mul(Mul(pitch,roll),Yaw(phase));
    SetPosition(hull,{129.f+.05f*step,33.f+std::sin(phase),-72.f+.07f*step});
    return hull;
}

static void replayGroundSeat(const CleanVR::Mat& authored,float& oldError){
    using namespace CleanVR;
    GroundSeatCamera camera;
    auto local=Identity();
    for(int i=0;i<180;++i){
        const auto hull=groundTestHull(i),native=Mul(authored,hull);
        const unsigned key=i<60?1:2;
        if(i==120)camera={}; // Recenter while still in the same seat.
        if(i==0||i==60||i==120)local=OriginalSeatLook::landAttachment(native,hull);
        const auto actual=camera.view(key,native,hull),expected=Mul(local,hull);
        for(float eye:{-.032f,.032f}){
            auto tracked=Yaw(.45f*std::sin(.03f*i));
            SetPosition(tracked,{eye+.11f,1.55f,.09f});
            const auto eyeView=Compose(actual,Identity(),tracked,1),reference=Compose(expected,Identity(),tracked,1);
            for(int row=0;row<4;++row)for(int col=0;col<4;++col)
                if(!(std::abs(eyeView.m[row][col]-reference.m[row][col])<1.e-6f))
                    throw std::runtime_error("Ground-seat stereo view differs from r194 on a bank or recenter");
        }
        for(int row=0;row<3;++row)for(int col=0;col<3;++col)
            oldError=std::max(oldError,std::abs(native.m[row][col]-expected.m[row][col]));
    }
}

static void replayMountedSeat(const CleanVR::Mat& authored,bool aircraft,float& oldError,bool pitchOnly=false){
    using namespace CleanVR;
    MountedSeatView view;
    bool stickArmed=false;
    for(int frame=0;frame<180;++frame){
        const auto hull=groundTestHull(frame);
        // Supply the same moving camera to both implementations, including an
        // off-center hinge. Individual mount simulation is verified separately.
        const auto native=Mul(Mul(authored,Yaw(.9f*std::sin(frame*.051f))),hull);
        const bool head=frame<50||frame>=90;
        const int seat=frame<135?1:2;
        if(frame==145)view={};
        if(frame==0||frame==50||frame==90||frame==135||frame==145){
            stickArmed=false;
            const auto local=Mul(native,Inverse(hull));
            const auto attachment=aircraft?local:OriginalSeatLook::landAttachment(native,hull);
            OriginalSeatLook::centerMounted(local,attachment,frame==50||frame==90);
        }
        view.base(seat,head,pitchOnly,native,hull,aircraft);
        const bool stick=frame%45>5 && frame%45<36;
        const bool allow=frame%20!=15;
        const float x=stick?.77f:0.f,y=stick?-.63f:0.f;
        constexpr float speed=75.f;
        constexpr double dt=1./90.;
        view.sample(x,y,speed,dt,allow);
        if(head&&!stick)stickArmed=true;
        if(head&&stick&&allow&&stickArmed){
            const auto step=[=](float v){return OriginalSeatLook::Axis(v)*speed*.01745329252f*float(dt);};
            OriginalSeatLook::moveMounted(!pitchOnly,step(x),step(y));
        }
        auto expected=head?OriginalSeatLook::VehicleHeading(hull):native;
        SetPosition(expected,Position(native));
        const auto actual=view.base(seat,head,pitchOnly,native,hull,aircraft);
        for(float eye:{-.032f,.032f}){
            auto tracked=Yaw(.5f*std::sin(frame*.03f));
            SetPosition(tracked,{.2f+eye,1.65f,-.12f});
            const auto reference=Compose(expected,Identity(),tracked,1);
            const auto result=Compose(actual,Identity(),tracked,1);
            for(int row=0;row<4;++row)for(int col=0;col<4;++col)
                if(!(std::abs(result.m[row][col]-reference.m[row][col])<1.e-6f))
                    throw std::runtime_error("Mounted camera differs from r194 at frame "+std::to_string(frame));
        }
        for(int row=0;row<3;++row)for(int col=0;col<3;++col)
            oldError=std::max(oldError,std::abs(native.m[row][col]-expected.m[row][col]));
    }
}
