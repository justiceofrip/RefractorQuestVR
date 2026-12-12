void Bf2World::recordHelicopterSeatViews(const char* phase,const FlightViewCapture& capture){
    auto& s=*state_;
    const auto& craft=s.assets.at(s.occupiedVehicle.value());
    // Change seats without advancing the round so every eye uses the same hull pose.
    for(int seat=0;seat<=int(craft.driver->passengers.size());++seat){
        if(!selectVehicleSeat(seat))throw std::runtime_error("Helicopter crew camera unavailable");
        if(capture)capture(phase);
        const auto camera=obf2::translation(s.origin)*vehicleCamera();
        std::printf("HELO SEAT CAMERA %s %s %d %.9g %.9g %.9g %.9g %.9g %.9g",
                    craft.templateName.c_str(),phase,occupiedSeat()+1,craft.position.x,craft.position.y,
                    craft.position.z,craft.rotation.x,craft.rotation.y,craft.rotation.z);
        for(float value:camera.m)std::printf(" %.9g",value);
        std::putchar('\n');
    }
    if(!selectVehicleSeat(0))throw std::runtime_error("Helicopter pilot could not retake the controls");
}

#include "helicopter_flight_test_pilot.inc"

void Bf2World::runHelicopterFlightChecks(bool inspectCrew,AircraftSoundObserver observer,void* context,
                                           const FlightViewCapture& capture){
    auto& s=*state_;
    beginRound();
    for(int tick=0;tick<300;++tick)advanceAircraftDrive(1.f/30.f,0,true);
    std::string reason;
    for(const auto& flag:s.round.flags())if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
    if(!s.encounter.alive())throw std::runtime_error("Could not deploy on Clean Sweep");
    unsigned count=0;
    for(size_t i=0;i<s.assets.size();++i){
        auto& craft=s.assets[i];
        if(craft.templateName!="usthe_uh60")continue;
        auto& sim=s.jetBodies.at(craft.spawner);
        const auto& body=sim.chassis.rigid.body;
        std::printf("HELO parked %zu %.7f %.7f %.7f speed %.6f wheels %u joints %zu\n",craft.spawner,
            body.position.x,body.position.y,body.position.z,obf2::length(body.velocity),sim.chassis.groundForces.count,
            sim.chassis.helicopter.joints.size());
        if(std::abs(body.position.y-40.6614618f)>.00025f || std::abs(craft.rotation.y-.0091567f)>.004f ||
           std::abs(craft.rotation.z+.0113895f)>.004f || obf2::length(body.velocity)>.004f ||
           sim.chassis.groundForces.count!=3 || sim.chassis.helicopter.joints.size()!=5 ||
           sim.spec.springs.size()!=3 || sim.spec.springs[0].grip!=2 || sim.spec.springs[1].grip!=2 ||
           sim.spec.springs[2].grip!=16)throw std::runtime_error("Original UH-60 parked equilibrium or suspension mismatch");
        ++count;
    }
    if(count!=1)throw std::runtime_error("Expected the original US helipad spawn");
    for(size_t i=0;i<s.assets.size();++i){
        auto& craft=s.assets[i];
        if(craft.templateName!="usthe_uh60")continue;
        auto& sim=s.jetBodies.at(craft.spawner);
        const auto& body=sim.chassis.rigid.body;
        s.body.position=obf2::transformPoint(craft.transform()*craft.driver->entries.front().pose,{});
        float heading=0;
        if(!useVehicle(heading)||occupiedSeat()!=0||s.occupiedVehicle!=i)throw std::runtime_error("UH-60 pilot boarding failed");
        if(inspectCrew)recordHelicopterSeatViews("parked",capture);
        const float start=body.position.y;
        AircraftStickFrame neutral{};
        advanceAircraftDrive(1.f/30.f,0,false,{},&neutral,observer,context);
        const HelicopterFlightTestPilot testPilot(body,start);
        const auto& rotorJoints=sim.chassis.helicopter.joints;
        const auto motor=std::find_if(rotorJoints.begin(),rotorJoints.end(),[](const auto& joint){
            return joint.motor && joint.motor->input==RotorInput::Throttle;
        });
        if(motor==rotorJoints.end())throw std::runtime_error("Helicopter pilot collective is missing");
        int lifted=-1,touched=-1,hoverTicks=0,fullContacts=0;
        float minHover=100,maxHover=0,touchSpeed=0,maxYaw=0;
        for(int tick=0;tick<1450;++tick){
            auto [throttle,yawDemand,pitch,roll,height,input]=testPilot(body,*motor->motor,s.densityZeroHeight,tick);
            advanceAircraftDrive(1.f/30.f,throttle,false,{yawDemand,0,0},&input,observer,context);
            // Native rotor transitions follow the actual pilot-engine ticks, including the neutral entry frame.
            if(tick==0 || tick==3 || tick==157 || tick==158 || tick==700){
                const auto& main=rotorFrames().at({craft.spawner,"usthe_uh60_rotor"});
                const auto& tail=rotorFrames().at({craft.spawner,"usthe_uh60_tailengine"});
                if(main.blurred!=(tick>=158) || tail.blurred!=(tick>=3))
                    throw std::runtime_error("UH-60 rotor geometry disagrees with the original pilot timeline");
            }
            if(tick>=550 && tick<582)maxYaw=std::max(maxYaw,std::abs(body.angularVelocity.y));
            const auto camera=obf2::translation(s.origin)*vehicleCamera();
            const auto expected=craft.transform()*craft.driver->camera.value();
            for(int k=0;k<16;++k)if(std::abs(camera.m[k]-expected.m[k])>.0003f)
                throw std::runtime_error("UH-60 cockpit detached from the moving hull");
            if(lifted<0 && sim.chassis.groundForces.count==0 && height>.12f)lifted=tick;
            if(inspectCrew && tick==560)recordHelicopterSeatViews("hover",capture);
            if(capture && tick==900)capture("descent");
            if(!inspectCrew)std::printf("HELO ROUTE %d %.9g %.9g %.9g %u\n",tick,body.position.x,body.position.y,
                                        body.position.z,sim.chassis.groundForces.count);
            if(tick>=450 && tick<700){
                if(sim.chassis.groundForces.count || std::abs(height-4.f)>.14f || std::abs(body.velocity.y)>.12f)
                    throw std::runtime_error("Pilot did not hold the helicopter hover");
                ++hoverTicks;minHover=std::min(minHover,height);maxHover=std::max(maxHover,height);
            }
            if(tick>=700 && sim.chassis.groundForces.count && touched<0){touched=tick;touchSpeed=body.velocity.y;}
            if(tick>=1260 && sim.chassis.groundForces.count==3)++fullContacts;
            if(!sim.chassis.hullContacts.empty())throw std::runtime_error("UH-60 maneuver struck the helipad with the hull");
            if(tick%30==0 || tick==1449)
                std::printf("HELO pilot %d %.0f alt %.5f vy %.5f pos %.3f %.3f pitch %.2f roll %.2f contacts %u\n",
                    tick,throttle,body.position.y-start,body.velocity.y,body.position.x,body.position.z,pitch,roll,sim.chassis.groundForces.count);
        }
        if(lifted<0 || touched<700 || hoverTicks!=250 || fullContacts<150 || std::abs(touchSpeed)>.8f || maxYaw<.08f)
            throw std::runtime_error("Incomplete UH-60 pilot takeoff, yaw, hover, or three-wheel landing");
        if(inspectCrew)recordHelicopterSeatViews("landed",capture);
        if(!selectVehicleSeat(1))throw std::runtime_error("Could not transfer out of the UH-60 pilot seat");
        AircraftStickFrame deflected{1,1,300};
        advanceAircraftDrive(1.f/30.f,1.f,false,{1,1,1},&deflected,observer,context);
        for(const auto& joint:sim.chassis.helicopter.joints)
            if(joint.motor && (joint.motor->rpm!=0 || joint.motor->blade!=0))
                throw std::runtime_error("Crew seat retained UH-60 pilot propulsion");
        if(rotorFrames().at({craft.spawner,"usthe_uh60_rotor"}).blurred ||
           rotorFrames().at({craft.spawner,"usthe_uh60_tailengine"}).blurred)
            throw std::runtime_error("UH-60 rotor geometry remained powered after the pilot left");
        std::printf("HELO PASS pilot liftoff %d hover %d ticks %.5f to %.5f m yaw %.5f touchdown %d vertical speed %.5f wheels %d\n",
                    lifted,hoverTicks,minHover,maxHover,maxYaw,touched,touchSpeed,fullContacts);
        break;
    }
}
