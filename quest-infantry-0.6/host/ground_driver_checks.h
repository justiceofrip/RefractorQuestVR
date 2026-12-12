#pragma once
#include "ground_driver_input.h"
#include <iostream>
#include <stdexcept>

inline void checkGroundDriverInput(){
    auto check=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    auto close=[](float a,float b){return std::abs(a-b)<2e-5f;};
    GroundDriverWheel wheel;
    wheel.center={.4f,.8f,-.3f};wheel.axis={0,0,1};wheel.zero={1,0,0};wheel.horn=true;
    auto point=[&](int hand,float angle){
        const float radius=hand?.21f:-.21f;
        return CleanVR::Add(wheel.center,{radius*std::cos(angle),radius*std::sin(angle),0});
    };
    for(int h=0;h<2;++h)wheel.contact[h]=point(h,0);
    unsigned frames=0;
    for(float lock:{-.85f,1.45f})for(int heldMask:{1,2,3}){
        wheel.lockRadians=lock;
        std::array<GroundDriverHand,2> hands{};
        GroundDriverInput driver;
        int seat=2,origin=8;
        bool triggers=true,usable=true,chord=false;
        std::uint64_t tick=1000;
        auto sample=[&](float stick=.0f,bool horn=false,bool boost=false){
            ++frames;tick+=11;
            return driver.sample(&wheel,hands,seat,origin,triggers,usable,chord,0,stick,horn,boost,tick);
        };
        for(int h=0;h<2;++h)hands[h]={true,0,0,point(h,0)};
        auto attach=[&](){
            for(auto& hand:hands){hand.trigger=0;hand.squeeze=0;}
            for(int h=0;h<2;++h)hands[h].hullPosition=point(h,0);
            sample();
            for(int h=0;h<2;++h)if(heldMask&(1<<h))hands[h].squeeze=.9f;
            auto start=sample();
            for(int h=0;h<2;++h)check(start.grabbed[h]==bool(heldMask&(1<<h)),"Wheel grasp pulse");
            check(start.immersive&&close(start.steer,0),"Wheel snapped on initial grip");
        };
        attach();
        for(int i=1;i<=480;++i){
            const float angle=.7f*std::sin(i*.023f);
            for(int h=0;h<2;++h){
                auto p=point(h,angle);
                if(heldMask==3)p=CleanVR::Add(p,{.14f*std::sin(i*.02f),.09f*std::cos(i*.03f),.02f});
                hands[h].hullPosition=p;
            }
            hands[1].trigger=.54f;hands[0].trigger=i%3==0?.31f:0.f;
            const auto value=sample(0,true,true);
            check(close(value.steer,angle/lock),"Wheel rotation or two-hand translation");
            check(close(value.throttle,i%3==0?-.25f:.5f),"Gas/brake priority");
            check(!value.grabbed[0]&&!value.grabbed[1]&&value.horn&&value.boost,"Wheel button or repeated pulse");
        }
        check(driver.ownsWheelGrip(seat,origin,tick+150,.9f,0)&&!driver.ownsWheelGrip(seat,origin,tick+151,.9f,0),"Wheel ownership expiry");
        check(!driver.ownsWheelGrip(seat+1,origin,tick,.9f,0)&&!driver.ownsWheelGrip(seat,origin+1,tick,.9f,0),"Wheel ownership moved to another seat");
        chord=true;auto blocked=sample(.8f,true,true);
        check(blocked.immersive&&!blocked.horn&&!blocked.boost&&blocked.steer==0&&blocked.throttle==0,"Wheel chord isolation");
        chord=false;check(sample().throttle==0,"Held grip latched after chord");
        triggers=false;attach();
        check(sample(.15f).throttle==0&&sample(-.3f).throttle==-.3f&&sample(1.2f).throttle==1,"Stick pedal deadzone or range");
        ++origin;check(sample(.9f).throttle==0,"Recenter retained a grip");
        attach();++seat;check(sample(.9f).throttle==0,"New vehicle retained a grip");
        attach();usable=false;check(!sample().immersive,"Lost focus retained controls");
        usable=true;check(sample(.9f).throttle==0,"Focus recovery requires grip release");
        std::array<GroundDriverHand,2> absent{};
        auto digital=driver.sample(nullptr,absent,seat,origin,false,true,false,-.26f,.25f,false,true,tick);
        check(!digital.immersive&&digital.steer==-1&&digital.throttle==0&&digital.boost,"Default stick controls");
    }
    std::cout<<"GROUND DRIVER INPUT PASS "<<frames<<" wheel and pedal frames across left, right and paired grips\n";
}
