#include "gunner_optics_checks.inc"

void Bf2World::runCapturedHelicopterChecks(bool inspectCrew,const FlightViewCapture& capture,const char* wheelAtlas){
    auto& s=*state_;
    struct AircraftReference {
        const char* model;
        float height, pitch, roll;
    };
    struct Site {
        const char* label;
        int point;
        std::size_t spawner;
        AircraftReference team1,team2;
        int settledFrom,minimumSettledTicks;
    };
    constexpr Site zatar{"ZATAR",501,1,{"ahe_havoc",50.154557f,-6.706458f,0.f},
                         {"ahe_ah1z",49.207735f,-.237003f,-.100399f},1260,150};
    constexpr Site dalian{"DALIAN",503,20,{"ahe_z10",154.694480f,.595087f,-.005925f},
                          {"ahe_ah1z",154.407468f,-.237145f,-.099751f},1400,50};
    const auto level=obf2::normalizeAssetPath(s.level.name);
    if(level!="zatar_wetlands" && level!="dalian_plant")throw std::runtime_error("Unsupported neutral helicopter site");
    const auto& site=level=="dalian_plant"?dalian:zatar;
    for(int side:{2,1}){
        beginRound();
        const auto point=std::find_if(s.round.flags().begin(),s.round.flags().end(),[&](const auto& cp){return cp.definition().id==site.point;});
        if(point==s.round.flags().end() || point->owner()!=0)throw std::runtime_error("The original helicopter control point must start neutral");
        const auto& reference=side==1?site.team1:site.team2;
        const char* model=reference.model;
        auto aircraft=[&](){return std::find_if(s.assets.begin(),s.assets.end(),[&](const auto& a){return a.templateName==model;});};
        if(aircraft()!=s.assets.end())throw std::runtime_error("Attack helicopter appeared before the original control point was claimed");
        std::string reason;
        for(const auto& flag:s.round.flags())if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
        if(!s.encounter.alive())throw std::runtime_error("US deployment failed");
        // Isolate one real capturer at the stock flag. The ordinary round's ownership and spawner do all placement.
        if(side==2)s.body.position=point->definition().position;
        std::vector<Enemy> actors;
        if(side==1){Enemy opposing{};opposing.team=1;opposing.health=100;opposing.feet=point->definition().position;actors.push_back(opposing);}
        for(int tick=0;tick<1800 && point->owner()!=side;++tick)
            s.round.advance(1.f/30.f,s.body.position,true,actors);
        if(point->owner()!=side)throw std::runtime_error("Control point capturer did not raise the stock flag");
        advanceEncounter(1.f/30.f,renderedFeet());
        const auto found=aircraft();
        if(found==s.assets.end() || found->controlPoint!=site.point || found->spawner!=site.spawner)
            throw std::runtime_error("Control point failed to select the matching original aircraft");
        const auto i=std::size_t(found-s.assets.begin());
        auto& craft=s.assets[i];
        auto& sim=s.jetBodies.at(craft.spawner);
        const auto& body=sim.chassis.rigid.body;
        const unsigned wheels=side==2?4u:3u;
        for(int t=0;t<600;++t)advanceAircraftDrive(1.f/30.f,0,true);
        std::printf("%s parked %s spawner %zu root %.8f %.8f %.8f side %d wheels %u/%u joints %zu rotors %zu hull %zu\n",
                    site.label,model,craft.spawner,body.position.y,craft.rotation.y,craft.rotation.z,side,
                    sim.chassis.groundForces.count,wheels,sim.chassis.helicopter.joints.size(),sim.chassis.helicopter.visualRotors.size(),sim.chassis.hullContacts.size());
        if(std::abs(body.position.y-reference.height)>.0003f || std::abs(craft.rotation.y-reference.pitch)>.01f ||
           std::abs(craft.rotation.z-reference.roll)>.01f || sim.chassis.groundForces.count!=wheels ||
           !sim.chassis.hullContacts.empty() || obf2::length(body.velocity)>.004f)
            throw std::runtime_error("Captured helicopter disagrees with its stock parked equilibrium");
        if(!craft.driver || craft.driver->entries.empty() || !craft.driver->camera)
            throw std::runtime_error("Captured helicopter is missing the pilot entry or camera");
        if(sim.spec.springs.size()!=wheels || sim.chassis.helicopter.visualRotors.size()!=2)
            throw std::runtime_error("Original helicopter wheels or twin rotor mounts missing");
        verifyHelicopterLanding(i,wheels,site.label,.14f,site.settledFrom,site.minimumSettledTicks,inspectCrew,capture,2.8f,1450,wheelAtlas);
    }
}

void Bf2World::verifyHelicopterLanding(std::size_t i,unsigned wheels,const char* label,float hoverBand,
                                      int settledFrom,int minimumSettledTicks,bool inspectCrew,const FlightViewCapture& capture,float verticalGain,int routeTicks,const char* wheelAtlas){
    auto& s=*state_;auto& craft=s.assets.at(i);auto& sim=s.jetBodies.at(craft.spawner);
    const auto& body=sim.chassis.rigid.body;
    s.body.position=obf2::transformPoint(craft.transform()*craft.driver->entries.front().pose,{});
    float heading=0;
    if(!useVehicle(heading)||occupiedSeat()!=0||s.occupiedVehicle!=i)throw std::runtime_error("Helicopter pilot boarding failed");
    if(inspectCrew)recordHelicopterSeatViews("parked",capture);
    const float start=body.position.y;
    AircraftStickFrame neutral{};
    advanceAircraftDrive(1.f/30.f,0,false,{},&neutral);
    const HelicopterFlightTestPilot testPilot(body,start,verticalGain);
    const auto& rotorJoints=sim.chassis.helicopter.joints;
    const auto motor=std::find_if(rotorJoints.begin(),rotorJoints.end(),[](const auto& joint){
        return joint.motor && joint.motor->input==RotorInput::Throttle;
    });
    if(motor==rotorJoints.end())throw std::runtime_error("Helicopter pilot collective is missing");
    int strikes=0;
    int lifted=-1,touched=-1,hoverTicks=0,fullContacts=0;
    float minHover=100,maxHover=0,touchSpeed=0,maxYaw=0;
    for(int tick=0;tick<routeTicks;++tick){
        auto [throttle,yawDemand,pitch,roll,height,input]=testPilot(body,*motor->motor,s.densityZeroHeight,tick);
        advanceAircraftDrive(1.f/30.f,throttle,false,{yawDemand,0,0},&input);
        if(tick>=550 && tick<582)maxYaw=std::max(maxYaw,std::abs(body.angularVelocity.y));
        const auto camera=obf2::translation(s.origin)*vehicleCamera();
        const auto expected=craft.transform()*craft.driver->camera.value();
        for(int k=0;k<16;++k)if(std::abs(camera.m[k]-expected.m[k])>.0003f)
            throw std::runtime_error("Helicopter cockpit detached from the moving hull");
        if(lifted<0 && sim.chassis.groundForces.count==0 && height>.12f)lifted=tick;
        if(inspectCrew && tick==560){
            if(wheelAtlas){
                const bool transport=craft.templateName=="chthe_z8";
                std::array<int,3> ticks{};
                replayFlyingSeatWheel(*this,craft,s.origin,wheelAtlas,[&]{
                    const int seat=occupiedSeat();
                    if(seat>0){
                        const int j=ticks.at(seat);
                        const float x=j<=4?0.f:j<=11?.76f:-.57f;
                        const float y=j<=4?0.f:j<=9?-.42f:.4f;
                        const AircraftGunnerView freeLookCamera{};
                        const auto id=CleanVR::Identity();
                        sampleGunnerCamera(1.f/30.f,freeLookCamera.cameraMouse(id,id,id,x,y,240.f));
                        auto actual=craft.transform();
                        std::printf("OPTIC BEFORE %s %d %.9g %.9g",craft.templateName.c_str(),j,x,y);
                        for(float v:actual.m)std::printf(" %.9g",v);
                        for(float v:body.orientation.m)std::printf(" %.9g",v);
                        std::printf(" %.9g %.9g %.9g\n",body.angularVelocity.x,body.angularVelocity.y,body.angularVelocity.z);
                    }
                    advanceAircraftDrive(1.f/30.f,0,false,{},&neutral);
                    if(seat>0){
                        const auto& motion=s.optics.at({craft.spawner,seat});
                        auto& j=ticks.at(seat);
                        const auto& definition=craft.driver->passengers.at(seat-1).optics;
                        std::printf("OPTIC AFTER %s %d",craft.templateName.c_str(),j++);
                        for(const auto& axis:motion.axes)std::printf(" %.9g %.9g",axis.angle,axis.rate);
                        const auto optical=motion.camera(*definition);
                        for(float v:optical.m)std::printf(" %.9g",v);
                        const auto native=vehicleCamera();
                        const auto combined=obf2::translation(s.origin*-1.f)*craft.transform()*optical;
                        for(int i=0;i<16;++i)if(std::abs(native.m[i]-combined.m[i])>.0001f)
                            throw std::runtime_error("F2 camera did not follow the moving optical mount");
                        std::printf("\n");
                        if(transport){
                            if(!definition->returningCamera)throw std::runtime_error("Missing independent Z-8 camera axes");
                            std::printf("CABIN PARTS %d %d %.9g %.9g",seat,j-1,motion.cameraAngles[0],motion.cameraAngles[1]);
                            for(const auto& joint:definition->joints){
                                std::printf(" %d",joint.geometryPart);
                                for(float v:s.jetSurfacePoses.at({craft.spawner,joint.geometryPart}).m)std::printf(" %.9g",v);
                            }
                            std::printf("\n");
                        }
                    }
                },transport?2:1);
                return;
            }
            recordHelicopterSeatViews("hover",capture);
            // The pilot releases the stick on returning to F1, as r194 requires.
            advanceAircraftDrive(0.f,0,false,{},&neutral);
        }
        if(capture && tick==900)capture("descent");
        if(!inspectCrew)std::printf("%s ROUTE %s %d %.9g %.9g %.9g %u\n",label,craft.templateName.c_str(),tick,body.position.x,
                                    body.position.y,body.position.z,sim.chassis.groundForces.count);
        if(tick>=450 && tick<700){
            const bool overSpeed=std::abs(body.velocity.y)>.12f;
            bool originalHover=false;
            if(overSpeed && std::string_view(label)=="DAQING" && craft.templateName=="ahe_z10" && tick==476){
                // The original single-player Z-10 crosses the test pilot's design target on this tick.
                constexpr float nativeDownwardVelocity=-.122083493f;
                originalHover=std::abs(body.velocity.y-nativeDownwardVelocity)<.0001f;
                std::printf("DAQING HOVER TARGET tick %d hostVy %.9g pcVy %.9g target %.3f\n",tick,body.velocity.y,nativeDownwardVelocity,.120);
            }
            if(sim.chassis.groundForces.count || std::abs(height-4.f)>hoverBand || (overSpeed && !originalHover))
                throw std::runtime_error("Helicopter failed to hold the requested hover");
            ++hoverTicks;minHover=std::min(minHover,height);maxHover=std::max(maxHover,height);
        }
        if(tick>=700 && sim.chassis.groundForces.count && touched<0){touched=tick;touchSpeed=body.velocity.y;}
        if(tick>=settledFrom && sim.chassis.groundForces.count==wheels)++fullContacts;
        if(!sim.chassis.hullContacts.empty())++strikes;
    }
    std::printf("%s FLIGHT %s lift %d hover %d %.7f %.7f yaw %.7f touchdown %d %.7f landed %d strikes %d\n",
                label,craft.templateName.c_str(),lifted,hoverTicks,minHover,maxHover,maxYaw,touched,touchSpeed,fullContacts,strikes);
    if(lifted<0 || touched<700 || hoverTicks!=250 || fullContacts<minimumSettledTicks ||
       std::abs(touchSpeed)>.8f || maxYaw<.08f || strikes)
        throw std::runtime_error("Incomplete Zatar pilot takeoff, hover, yaw, or controlled landing");
    if(inspectCrew)recordHelicopterSeatViews("landed",capture);
    if(!selectVehicleSeat(1))throw std::runtime_error("Could not transfer to the stock gunner seat");
    AircraftStickFrame right{1,1,300};advanceAircraftDrive(1.f/30.f,1.f,false,{1,1,1},&right);
    for(const auto& j:sim.chassis.helicopter.joints)
        if(j.motor && (j.motor->rpm!=0 || j.motor->blade!=0))throw std::runtime_error("Gunner seat retained pilot propulsion");
}
