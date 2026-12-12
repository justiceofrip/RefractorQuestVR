#include "vehicle_seat_wheel.h"
#include "vehicle_buttons.h"
#include "ground_driver_checks.h"
#include <fstream>
#include <iostream>
#include "vehicle_view.h"
#include "mounted_seat_view.h"
#include "seated_tracking_reference.h"
namespace OriginalSeatLook {
    using namespace CleanVR;
    float vehicleLookYaw{},vehicleLookPitch{};
    struct Settings {float turnDeadzone=.22f;};
    Settings Config(){return {};}
#include "pcvr_free_look_reference.inl"
}
#include <iterator>
#include "ground_seat_camera_checks.h"

int main(int argc,char** argv) try {
    using namespace CleanVR;
    if(argc<2||argc>3)return 2;
    checkGroundDriverInput();
    std::ifstream file(argv[1],std::ios::binary);
    std::vector<std::uint8_t> atlas((std::istreambuf_iterator<char>(file)),{});
    VehicleSeatWheel wheel;wheel.load(atlas.data(),atlas.size());
    std::vector<std::uint8_t> image;
    auto require=[](bool ok){if(!ok)throw std::runtime_error("Seat wheel replay failed");};
    // Two announcements arrive before the first effective frame. A manual
    // recenter between them must preserve the second runtime change.
    for(const int hz:{72,90,120}){
        TrackingOriginChanges changes;
        SeatedTrackingReference reference;
        const std::int64_t dt=1000000000/hz;
        changes.times.insert(5*dt);
        changes.times.insert(2*dt);
        changes.times.insert(2*dt);
        for(int frame=0;frame<8;++frame){
            const auto time=frame*dt;
            const bool valid=frame!=2 && frame!=3;
            const bool due=changes.due(time);
            require(due==(frame>=2 && frame<=5));
            if(!valid)continue;
            auto head=Yaw(frame<2?.5f:frame<5?-.9f:1.4f);
            SetPosition(head,{frame<2?.2f:frame<5?1.2f:-.8f,1.65f,-.3f});
            if(frame==0 || frame==1 || due){
                reference.recenter(head);
                changes.appliedThrough(time);
            }
            for(const float x:{-.032f,.032f}){
                auto localEye=Identity();SetPosition(localEye,{x,0,0});
                const auto seat=groundTestHull(frame);
                const auto expected=Mul(localEye,seat);
                const auto actual=Compose(seat,reference.pose,Mul(localEye,head),1);
                for(int row=0;row<4;++row)for(int col=0;col<4;++col)
                    require(std::abs(actual.m[row][col]-expected.m[row][col])<2.e-5f);
            }
        }
        require(!changes.due(8*dt));
    }
    require(pcvrSeatRole("unprofiled_native_pco")==VehicleRole::Vehicle);
    float oldError=0;
    if(argc==3){
        const bool mounted=std::string_view(argv[2])=="--mounted-seats";
        if(!mounted&&std::string_view(argv[2])!="--ground-seats")return 2;
        int count=0;std::string label;
        while(std::cin>>label){
            Mat authored{};
            for(auto& row:authored.m)for(float& value:row)if(!(std::cin>>value))return 2;
            if(!Rigid(authored))throw std::runtime_error("Invalid archive seat "+label);
            if(mounted)replayMountedSeat(authored,false,oldError);
            else replayGroundSeat(authored,oldError);
            ++count;
        }
        require(count>0);
        std::cout<<(mounted?"ARCHIVED MOUNTED SEATS ":"ARCHIVED GROUND SEATS ")<<count<<" stereo frames "<<count*180<<" prior maximum basis error "<<oldError<<"\n";
    }
    // An authored seat facing sideways makes the difference observable even
    // when the local map installation only supplies forward-facing drivers.
    replayGroundSeat(Yaw(1.1f),oldError);
    replayMountedSeat(Yaw(.72f),true,oldError);
    replayMountedSeat(Yaw(-.31f),false,oldError,true);
    require(oldError>.01f);
    for(bool seated:{false,true})for(bool wheelDriver:{false,true})for(bool armed:{false,true}){
        const bool expected=seated ? wheelDriver : !armed;
        require(vehicleUseFromB(true,seated,wheelDriver,armed,false)==expected);
        require(!vehicleUseFromB(false,seated,wheelDriver,armed,false));
        require(!vehicleUseFromB(true,seated,wheelDriver,armed,true));
    }
    const auto head=Identity();const Vec start{.1f,-.35f,.3f};
    for(int k=0;k<8;++k){
        auto hand=Identity();SetPosition(hand,start);
        const auto press=[&](bool down,int t){return wheel.update(true,down,1,12,t,head,hand);};
        wheel.close();require(!press(true,100).consumed);press(false,111);
        require(press(true,122).ms==25&&wheel.active);
        require(wheel.draw(122,image));wheel.presented(122);
        require(image.size()==512*512*4&&image[(256*512+256)*4+1]==255);
        const float angle=k*3.14159265f/4;
        SetPosition(hand,Point({.087f*std::sin(angle),.087f*std::cos(angle),0},wheel.panel));
        require(press(true,134).ms==18&&!wheel.draw(134,image));
        require(wheel.draw(160,image));wheel.presented(160);
        const auto native=atlas.begin()+(k+1)*512*512*4;
        int differences=0;
        for(size_t i=0;i<image.size();++i)differences+=image[i]!=native[i];
        require(differences>0&&differences<=121*4);
        auto release=press(false,170);
        require(release.seat==k&&release.ms==35&&!wheel.active);
        require(press(false,250).consumed&&press(false,290).consumed&&!press(false,300).consumed);
    }
    auto hand=Identity();SetPosition(hand,start);
    for(int scenario=0;scenario<7;++scenario){
        wheel.close();SetPosition(hand,start);
        wheel.update(true,false,1,12,100,head,hand);wheel.update(true,true,1,12,112,head,hand);
        require(wheel.draw(112,image));wheel.presented(112);
        if(scenario!=0)SetPosition(hand,Point({.08f,.04f,0},wheel.panel));
        wheel.update(true,true,1,12,124,head,hand);
        if(scenario==6)SetPosition(hand,Point({0,0,.8f},wheel.panel));
        auto release=wheel.update(scenario!=2,false,scenario==3?2:1,scenario==4?13:12,scenario==5?600:137,head,hand);
        require(release.seat==-1&&!wheel.active);
    }
    VehicleButtons buttons;
    auto sample=[&](int t,bool rc,float grip,bool chord=false){return buttons.update(true,true,chord,grip,rc,t);};
    require(!sample(0,true,1).nextWeapon&&!sample(10,false,0).countermeasure);
    require(sample(15,true,.66f).nextWeapon&&!sample(94,true,.5f).countermeasure);
    require(sample(95,true,.43f).countermeasure&&!sample(97,false,0).countermeasure);
    require(!sample(105,true,0).countermeasure&&sample(140,false,0).countermeasure);
    require(sample(259,false,0).countermeasure&&!sample(260,false,0).countermeasure);
    require(!sample(270,true,.8f,true).countermeasure&&!sample(280,false,.7f).nextWeapon);
    require(!sample(380,false,0).countermeasure);
    // The grip and stick click remain independent when one action becomes inactive.
    VehicleButtons partial;
    partial.update(true,true,false,0.f,false,0);
    partial.update(true,true,false,0.f,true,5);
    auto rightLost=partial.update(true,true,false,.8f,std::nullopt,20);
    require(rightLost.nextWeapon&&!rightLost.countermeasure);
    auto rightRestored=partial.update(true,true,false,.8f,true,100);
    require(!rightRestored.nextWeapon&&!rightRestored.countermeasure);
    require(!partial.update(true,true,false,.8f,false,150).countermeasure);
    partial.update(true,false,false,0.f,true,160);
    require(partial.update(true,false,false,0.f,false,170).countermeasure);
    require(!partial.update(true,true,false,.8f,std::nullopt,175).nextWeapon);
    partial.update(true,true,false,0.f,std::nullopt,180);
    require(partial.update(true,true,false,.8f,std::nullopt,185).nextWeapon);
    require(pcvrLandLookSeat("usjep_hmmwv")&&pcvrLandLookSeat("jep_vodnik")&&!pcvrLandLookSeat("usair_f15"));
    int lookFrames=0;
    for(int hz:{72,90,120})for(float speed:{10.f,75.f,180.f}){
        VehicleFreeLook look;
        using namespace OriginalSeatLook;
        vehicleLookYaw=vehicleLookPitch=0;
        auto seat=Yaw(.73f);
        auto bank=Identity();
        bank.m[0][0]=bank.m[1][1]=std::cos(.61f);
        bank.m[0][1]=std::sin(.61f);bank.m[1][0]=-bank.m[0][1];
        seat=Mul(bank,seat);SetPosition(seat,{133.f,53.f,-197.f});
        look.sample(.9f,1.f,speed,1./hz);require(!look.armed&&!look.yaw&&!look.pitch);
        look.sample(0,0,speed,0);
        for(int i=0;i<1320;++i){
            const float x=i<480?.8f:i<960?-.92f:std::cos(i*.1f);
            const float y=i<480?1.f:i<960?-1.f:std::sin(i*.09f);
            const double elapsed=i==991?.3:i==1092?.08:1./hz;
            look.sample(x,y,speed,elapsed);
            if(elapsed<=.15){
                const float dt=float(std::min(elapsed,.05));
                update(Axis(x)*speed*.01745329252f*dt,Axis(y)*speed*.01745329252f*dt);
            }
            const auto expected=VehicleLookBase(seat),actual=look.apply(seat);
            for(int row=0;row<4;++row)for(int col=0;col<4;++col)
                require(std::abs(expected.m[row][col]-actual.m[row][col])<2.e-5f);
            ++lookFrames;
        }
    }
    std::cout<<"VEHICLE FREE LOOK PASS "<<lookFrames<<" original camera frames at 72/90/120 Hz\n";
    require(pcvrAimedSeat("aav_tunguska")&&pcvrAimedSeat("ahe_ah1z_cogunner"));
    require(!pcvrAimedSeat("ahe_ah1z")&&!pcvrAimedSeat("aav_tunguska_cupolabase")&&!pcvrAimedSeat("unknown"));
    struct Pose { Vec position; float yaw; };
    const Vec reference{.8f,1.65f,-.6f};
    const Vec leanedHead{.42f,1.72f,-.21f};
    for(int turn=0;turn<360;turn+=15){
        const float radians=turn*3.14159265f/180.f;
        for(float side:{-.032f,.032f}){
            const Vec offset{side*std::cos(radians),0,side*std::sin(radians)};
            const Pose eye{Add(leanedHead,offset),radians};
            const auto locked=gunnerEyePose(eye,leanedHead,reference,true);
            const auto unlocked=gunnerEyePose(eye,leanedHead,reference,false);
            require(std::abs(locked.position.x-reference.x-offset.x)<1e-6f&&
                    std::abs(locked.position.z-reference.z-offset.z)<1e-6f&&
                    locked.position.y==reference.y&&locked.yaw==radians);
            require(unlocked.position.x==eye.position.x&&unlocked.position.y==eye.position.y&&
                    unlocked.position.z==eye.position.z&&unlocked.yaw==radians);
        }
    }
    std::cout<<"SEAT WHEEL PASS 8 sectors, 9 original GDI states, cancellation, release timing and PCVR grip/stick vehicle button gestures\n";
    return 0;
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
