#include <fstream>
#include "jet_sortie_checks.inc"

void Bf2World::runJetFlightChecks(const std::string& recording,bool inspectBoost) {
    auto& s=*state_;
    // Original Clean Sweep SP_16 equilibrium data. Independently solved from the local
    // PC heightmap, hangar collision mesh, mounted gear, and per-spring force and torque.
    std::map<std::string,obf2::Mat4> firstParkedPose;
    for(bool testWheelGrip:{true,false})for(const char* name:{"usair_f15","ruair_su34"}){
        if(inspectBoost && !testWheelGrip)continue;
        beginRound();
        // Check the undeployed interval once in 30 Hz ticks and once in 100 ms frames.
        // Full stick deflection on the deployment screen must leave both jets unpowered.
        const auto frameTime=testWheelGrip?1.f/30.f:.1f;
        for(int frame=0;frame<(testWheelGrip?300:100);++frame){
            advanceAircraftDrive(frameTime,1.f,true,{1,1,1});
            if(frame!=(testWheelGrip?2:0))continue;
            for(const auto& craft:s.assets)if(craft.templateName==name){
                auto pose=craft.transform();
                if(testWheelGrip)firstParkedPose[name]=pose;
                else for(int k=0;k<16;++k)if(std::abs(pose.m[k]-firstParkedPose.at(name).m[k])>.00001f)
                    throw std::runtime_error("Delayed display frame dropped a pre-deployment aircraft tick");
            }
        }
        std::string reason;
        for(const auto& flag:s.round.flags())if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
        if(!s.playerDeployed)throw std::runtime_error("No aircraft test deployment");
        bool found=false;
        for(size_t index=0;index<s.assets.size();++index){
            auto& craft=s.assets[index];
            if(craft.templateName!=name)continue;
            found=true;
            const bool north=craft.templateName=="usair_f15";
            const float pcHeight=north?41.36000554f:33.27533605f;
            const float pcPitch=north?-.55722191f:-.30473593f;
            const float pcRoll=north?.05378011f:.00841390f;
            if(std::abs(craft.position.y-pcHeight)>.0002f || std::abs(craft.rotation.y-pcPitch)>.002f ||
               std::abs(craft.rotation.z-pcRoll)>.002f)throw std::runtime_error("Stock runway equilibrium mismatch");
            if(!testWheelGrip){
                PilotMouse mouse;
                mouse.sample(0,0,0,300);
                mouse.sample(.1f,1,-1,300);
                if(mouse.pending!=std::array<int,2>{15,15})throw std::runtime_error("Slow frame changed PCVR pilot mouse cap");
                std::printf("JET CLOCK PASS %s\n",name);
            }
            const auto& rig=*craft.driver;
            s.body.position=obf2::transformPoint(craft.transform()*rig.entries.front().pose,{});
            float heading=0;
            if(!useVehicle(heading)||occupiedSeat()!=0||s.occupiedVehicle!=index)
                throw std::runtime_error("Failed to enter aircraft pilot seat");
            const auto& entry=s.jetBodies.at(craft.spawner);
            const auto& body=entry.chassis.rigid.body;
            if(inspectBoost) {
                const auto& drives=s.jetDrives.at(craft.spawner);
                if(drives.size()!=2)throw std::runtime_error("Archived jet should have two engines");
                int boostedAir=0;float highest=0.f;
                for(int step=0;step<620;++step){
                    AircraftStickFrame stick{};
                    stick.boost=(step<20 || (step>=40 && step<85) || (step>=92 && step<255) || (step>=290 && step<500));
                    stick.y=step>=255 && obf2::length(body.velocity)>55 && craft.rotation.y>-12.f?.70f:0.f;
                    JetPilotAxes axes{};
                    if(std::getenv("BF2_JET_MANEUVER")){
                        if(step>=385 && step<390)stick.x=.75f;
                        if(step>=405 && step<410)stick.x=-.75f;
                        if(step>=430 && step<434)axes.yaw=1.f;
                        if(step>=446 && step<450)axes.yaw=-1.f;
                        if(step>=485 && step<489)stick.y=-.65f;
                        if(step>=510 && step<514)stick.y=.65f;
                    }
                    if(std::getenv("BF2_JET_UTILITY") && step>=380 && step<400){
                        // An ordinary pilot holds X, the left stick and L3.
                        // Both right-stick axes stay deflected across both transitions.
                        stick.utility=step>=383 && step<394;
                        stick.x=.73f;
                        stick.y=-.66f;
                        axes.yaw=step<389?1.f:-1.f;
                    }
                    float throttle=step<12?0.f:step<20?-1.f:1.f;
                    const bool suppressed=step>=103 && step<110;
                    if(step==64 && !selectVehicleSeat(1))throw std::runtime_error("Jet crew step failed");
                    if(step==77 && !selectVehicleSeat(0))throw std::runtime_error("Jet pilot step failed");
                    const bool driving=occupiedSeat()==0;
                    const auto pose=entry.chassis.pose();
                    const auto velocity=body.velocity;
                    auto normal=drives;
                    for(auto& engine:normal)
                        engine.contribution=engine.engine.step(engine.spec,pose,velocity,s.densityZeroHeight,driving,
                                                               driving&&!suppressed?throttle:0.f);
                    advanceAircraftDrive(1.f/30.f,throttle,suppressed,axes,&stick);
                    const auto& boost=entry.chassis.afterburner;
                if(std::getenv("BF2_JET_GROUND_TRACE")){
                    const auto& chassis=entry.chassis;const auto& motion=body;const int f=step;
                    auto vector=[](obf2::Vec3f v){std::printf(" %.9g %.9g %.9g",v.x,v.y,v.z);};
                    std::printf("GEAR BODY %s %d",name,f);
                    vector(motion.position);vector(chassis.hullCorrection);
                    for(int k=0;k<3;k++)vector({motion.orientation.m[4*k],motion.orientation.m[4*k+1],motion.orientation.m[4*k+2]});
                    vector(motion.velocity);vector(motion.angularVelocity);
                    std::printf(" %zu\n",chassis.hullContacts.size());
                    for(size_t k=0;k<chassis.gear.size();++k){
                        const auto& wheel=chassis.gear[k];
                        const auto& spring=entry.spec.springs[k];
                        std::printf("GEAR WHEEL %s %d %s %u",name,f,spring.name.c_str(),wheel.contact.count);
                        vector(wheel.contact.normal);vector(wheel.contact.correction);vector(wheel.localOffset);
                        vector(wheel.suspension.previousDisplacement);
                        std::printf(" %.9g %d",wheel.tire.wheelSpeed,wheel.tire.sticking);
                        std::putchar('\n');
                    }
                    for(size_t j=0;j<entry.spec.joints.size();++j){
                        const auto& joint=entry.spec.joints[j];const auto& state=chassis.joints[j];
                        if(joint.kind==JetGearKind::LandingGear || joint.kind==JetGearKind::Steering)
                            std::printf("GEAR JOINT %s %d %s %.9g %.9g %.9g\n",name,f,joint.name.c_str(),
                                state.movement.axes[0].pitch,state.movement.axes[1].pitch,state.movement.axes[2].pitch);
                    }
                    std::printf("GEAR FORCE %s %d",name,f);
                    const auto& forces=chassis.groundForces.forces;
                    vector(forces.acceleration);vector(forces.angularAcceleration);
                    vector(forces.externalAcceleration);vector(forces.externalAngularAcceleration);
                    std::putchar('\n');

                }
                if(std::getenv("BF2_JET_NATIVE_TRACE")){
                    const auto hull=entry.chassis.pose();const auto v=body.velocity,w=body.angularVelocity;
                    std::printf("JET BODY %s %d %u %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g",name,step,
                        unsigned(entry.chassis.groundForces.count),int(entry.chassis.hullContacts.size()),s.densityZeroHeight,v.x,v.y,v.z,w.x,w.y,w.z);
                    for(float f:hull.m)std::printf(" %.9g",f);std::putchar('\n');
                    for(const auto& a:drives)std::printf("JET MOTOR %s %d %s %.9g %.9g %.9g\n",name,step,a.name.c_str(),a.engine.roll,a.engine.rpm,a.engine.load);
                    for(const auto& a:s.jetWings.at(craft.spawner))std::printf("JET WING %s %d %s %.9g %.9g %.9g %.9g %.9g %.9g\n",
                        name,step,a.name.c_str(),a.control.pitch,a.control.rate,a.control.regulatorDemand,a.contribution.acceleration.x,a.contribution.acceleration.y,a.contribution.acceleration.z);
                }
                const auto& glow=jetBoostSprites();
                if(glow.size()!=(boost.reserve.sprinting?drives.size():0))throw std::runtime_error("Native boost and exhaust attachment count differ");
                if(std::getenv("BF2_EXHAUST_TRACE")){
                    const auto hull=entry.chassis.pose();
                    std::printf("EXHAUST HULL %s %d %.9g %.9g %.9g",name,step,s.origin.x,s.origin.y,s.origin.z);
                    for(float v:hull.m)std::printf(" %.9g",v);
                    for(const auto& drive:drives)std::printf(" %.9g",drive.engine.roll);
                    std::printf("\n");
                    if(step==449)for(const auto& [part,matrix]:jetSurfacePoses()){
                        if(part.first!=craft.spawner)continue;
                        std::printf("EXHAUST SURFACE %s %d %d",name,step,part.second);
                        for(float v:matrix.m)std::printf(" %.9g",v);
                        std::printf("\n");
                    }
                    for(const auto& fx:glow){
                        std::printf("EXHAUST POSE %s %d %llu %s %.9g",name,step,static_cast<unsigned long long>(fx.serial),fx.bundle.c_str(),fx.ageSeconds);
                        for(float v:fx.renderTransform.m)std::printf(" %.9g",v);
                        std::printf("\n");
                    }
                }

                    if(body.position.y>pcHeight+3.f && entry.chassis.groundForces.count==0 && boost.reserve.sprinting)++boostedAir;
                    highest=std::max(highest,body.position.y-pcHeight);
                    if(!entry.chassis.hullContacts.empty())throw std::runtime_error("Jet struck the ground during boosted departure");
                    std::printf("BOOST TICK %s %d %d %d %d %.9g %d %.9g %.9g",name,step,driving,suppressed,
                        stick.boost,throttle,boost.reserve.sprinting,boost.reserve.stamina,boost.factor);
                    for(size_t m=0;m<drives.size();++m){
                        const auto& a=normal[m];const auto& b=drives[m];
                        if(a.engine.rpm!=b.engine.rpm || a.engine.load!=b.engine.load)
                            throw std::runtime_error("Afterburner altered the current engine torque feedback");
                        const auto v=a.contribution.acceleration;const auto w=b.contribution.acceleration;
                        std::printf(" %.9g %.9g %.9g %.9g %.9g %.9g",v.x,v.y,v.z,w.x,w.y,w.z);
                    }
                    std::putchar('\n');
                }
                if(boostedAir<50 || highest<40)throw std::runtime_error("Missing airborne afterburner interval");
                std::printf("JET BOOST ROUTE PASS %s boostedAirborneTicks=%d climb=%.4f\n",name,boostedAir,highest);
                break;
            }

            if(testWheelGrip){
                AircraftStickFrame neutral{};
                advanceAircraftDrive(1.f/30.f,0,false,{},&neutral);
                for(int tick=0;tick<128;++tick){
                    if(tick==115 && !selectVehicleSeat(1))throw std::runtime_error("Failed to move from pilot to crew");
                    if(tick==121 && !selectVehicleSeat(0))throw std::runtime_error("Failed to retake pilot seat");
                    const auto before=entry.chassis.gear;
                    advanceAircraftDrive(1.f/30.f,1.f,false,{},&neutral);
                    if(tick<111)continue;
                    const auto& tires=entry.chassis.groundForces;
                    if(tires.count!=entry.chassis.gear.size())throw std::runtime_error("Lost a wheel during the slow taxi replay");
                    auto vector=[](obf2::Vec3f v){std::printf(" %.9g %.9g %.9g",v.x,v.y,v.z);};
                    std::printf("JET TIRES %s %d %d",name,tick,occupiedSeat());
                    vector(body.position);
                    for(int i=0;i<3;++i)vector({body.orientation.m[4*i],body.orientation.m[4*i+1],body.orientation.m[4*i+2]});
                    vector(body.velocity);vector(body.angularVelocity);
                    vector(tires.forces.acceleration);vector(tires.forces.angularAcceleration);
                    vector(tires.forces.externalAcceleration);vector(tires.forces.externalAngularAcceleration);
                    std::putchar('\n');
                    for(size_t j=0;j<before.size();++j){
                        const auto& wheel=entry.chassis.gear[j];
                        const auto& prior=before[j].tire;
                        const auto& spring=entry.spec.springs[j];
                        if(int(spring.grip)==16 && occupiedSeat()==1 &&
                           std::abs(wheel.tire.wheelSpeed-prior.wheelSpeed*.9f)>.00002f)
                            throw std::runtime_error("Legacy jet wheel did not brake after leaving the pilot seat");
                        if(tick==114 && int(spring.grip)==16 && std::abs(wheel.tire.wheelSpeed)<1.f)
                            throw std::runtime_error("Original free-rolling wheel did not follow the occupied pilot taxi");
                        std::printf("JET TIRE %s %d %s %d %.9g %d %.9g %u\n",
                            name,tick,spring.name.c_str(),int(prior.sticking),prior.wheelSpeed,
                            int(wheel.tire.sticking),wheel.tire.wheelSpeed,wheel.contact.count);
                    }
                }
                std::printf("JET TIRE PASS %s\n",name);
                break;
            }
            const auto start=body.position;
            const auto parked=entry.chassis.pose();
            const auto& pieces=s.library->soldierPieces(craft.templateName);
            obf2::server::CollisionWorld localSoldier;
            if(pieces.empty())throw std::runtime_error("No stock soldier collision geometry on jet");
            localSoldier.addMovable(pieces,obf2::Mat4::identity());
            bool checkedViews=false;
            AircraftStickFrame stick{};
            advanceAircraftDrive(1.f/30.f,0,false,{},&stick);
            bool rolled=false;
            int firstAirborne=-1;
            float liftoffHeight=0.f;
            for(int frame=0;frame<900;++frame){
                const auto speed=obf2::length(body.velocity);
                stick.y=(speed>55 && craft.rotation.y>-12.f)?.70f:0;
                advanceAircraftDrive(1.f/30.f,1.f,false,{},&stick);
                float height=body.position.y-s.level.groundContactAt(body.position).height;
                int touching=0;
                for(const auto& spring:entry.chassis.gear)touching+=spring.contact.count>0;
                if(touching && speed>40)rolled=true;
                if(!touching && firstAirborne<0){
                    if(!rolled)throw std::runtime_error("Jet left its stand before the ground roll");
                    firstAirborne=frame;
                    liftoffHeight=body.position.y;
                }
                if(touching && firstAirborne>=0)throw std::runtime_error("Wheels recontacted during sustained climb");
                if(!recording.empty() && firstAirborne>=0 && frame-firstAirborne==45){
                    verifyJetSortie(index,parked,recording,firstAirborne);
                    break;
                }
                if(!checkedViews && firstAirborne>=0 && frame-firstAirborne>=150){
                    const auto current=entry.chassis.pose();
                    const auto velocity=occupiedVehicleVelocity();
                    if(!velocity || obf2::length(*velocity-body.velocity)>1.e-4f || obf2::length(*velocity)<55)
                        throw std::runtime_error("Pilot instrument velocity disagrees with the moving hull");
                    const auto camera=obf2::translation(s.origin)*vehicleCamera(), expected=current*rig.camera.value();
                    for(int k=0;k<16;++k)if(std::abs(camera.m[k]-expected.m[k])>.0003f)
                        throw std::runtime_error("Cockpit camera lost the moving hull");
                    const auto& markers=originalHud().manager().mapAssets();
                    auto marker=std::find_if(markers.begin(),markers.end(),[&](const auto& m){
                        return std::abs(m.worldX-body.position.x)<.0001f && std::abs(m.worldZ-body.position.z)<.0001f;
                    });
                    if(marker==markers.end())throw std::runtime_error("Minimap icon stayed at the runway");
                    bool projectileMoved=false,soldierMoved=false;
                    for(int x=-6;x<=6 && !(projectileMoved&&soldierMoved);++x)for(int z=-7;z<=7;++z){
                        const obf2::Vec3f localA{float(x),3,float(z)},localB{float(x),-.6f,float(z)};
                        auto local=entry.localProjectiles.trace(localA,localB);
                        if(local.hit && !projectileMoved){
                            auto actual=traceProjectile(obf2::transformPoint(current,localA),obf2::transformPoint(current,localB));
                            auto old=traceProjectile(obf2::transformPoint(parked,localA),obf2::transformPoint(parked,localB));
                            projectileMoved=actual.hit && std::abs(actual.fraction-local.fraction)<.0001f &&
                                            actual.material==local.material && !old.hit;
                        }
                        if(!soldierMoved){
                            std::vector<obf2::server::MeshContact> source,actual,old;
                            const auto motion=localB-localA;
                            localSoldier.sphereContacts(localA,motion,.2f,source);
                            if(source.empty())continue;
                            s.collision->sphereContacts(obf2::transformPoint(current,localA),obf2::transformDirection(current,motion),.2f,actual);
                            s.collision->sphereContacts(obf2::transformPoint(parked,localA),obf2::transformDirection(parked,motion),.2f,old);
                            soldierMoved=old.empty() && !actual.empty() && std::any_of(actual.begin(),actual.end(),[&](const auto& h){
                                return std::any_of(source.begin(),source.end(),[&](const auto& l){
                                    return h.material==l.material && obf2::length(h.point-obf2::transformPoint(current,l.point))<.002f;});
                            });
                        }
                    }
                    if(!projectileMoved || !soldierMoved)throw std::runtime_error(std::string("Stale collision shape ")+name+
                        " projectile="+std::to_string(projectileMoved)+" soldier="+std::to_string(soldierMoved));
                    if(firstAirborne<0 || frame-firstAirborne<145 || body.position.y<liftoffHeight+50.f)
                        throw std::runtime_error("Pilot failed to sustain a climb after the runway roll");
                    std::printf("JET CAMERA %s %.8f %.8f %.8f %.8f %.8f %.8f",name,
                                craft.position.x,craft.position.y,craft.position.z,craft.rotation.x,craft.rotation.y,craft.rotation.z);
                    for(float value:camera.m)std::printf(" %.8f",value);
                    std::putchar('\n');
                    checkedViews=true;
                    std::printf("JET FLIGHT PASS %s cockpit=1 velocity=1 hud=1 projectile=1 soldier=1 cleared_spawn=1\n",name);
                }
                if(frame%15==0)
                    std::printf("JET FLIGHT SAMPLE %s %d %.6f %.6f %.6f %.6f %.6f %.6f %d\n",name,frame,body.position.x,
                        body.position.y,body.position.z,obf2::length(body.velocity),height,craft.rotation.y,touching);
                if(height<0 || height>125 || obf2::length(body.position-start)>1100)break;
            }
            if(!recording.empty())break;
            if(!checkedViews)throw std::runtime_error("Pilot replay ended before moving-shape check");
            // Reuse this pilot, spooled engines and retracted gear after the climb. Seed a
            // repeatable final approach to the same stock strip, then use the ordinary drive tick.
            auto& chassis=s.jetBodies.at(craft.spawner).chassis;
            auto& motion=chassis.rigid.body;
            auto gearCount=[&](){
                return std::count_if(chassis.joints.begin(),chassis.joints.end(),[](const auto& j){return j.movement.raised;});
            };
            auto recordSeatCamera=[&](const char* phase){
                const auto camera=obf2::translation(s.origin)*vehicleCamera();
                std::printf("JET SEAT CAMERA %s %s %d %.9g %.9g %.9g %.9g %.9g %.9g",name,phase,occupiedSeat()+1,
                            craft.position.x,craft.position.y,craft.position.z,craft.rotation.x,craft.rotation.y,craft.rotation.z);
                for(float v:camera.m)std::printf(" %.9g",v);
                std::putchar('\n');
            };
            auto dumpDrawingPose=[&](const char* phase){
                for(const auto& [key,m]:s.jetSurfacePoses){
                    if(key.first!=craft.spawner)continue;
                    if(std::none_of(entry.spec.joints.begin(),entry.spec.joints.end(),[&](const auto& node){return node.geometryPart==key.second;}))continue;
                    std::printf("JET GEAR DRAW %s %s %zu %d",name,phase,craft.spawner,key.second);
                    for(auto value:m.m)std::printf(" %.9g",value);
                    std::putchar('\n');
                }
            };
            if(!gearCount())throw std::runtime_error("Gear did not retract during the climb");
            dumpDrawingPose("raised");
            stick={};
            for(int tick=0;tick<250;++tick)advanceAircraftDrive(1.f/30.f,-1.f,false,{},&stick);
            auto inbound=obf2::transformDirection(parked,{0,0,-1});
            inbound.y=0;
            inbound=inbound*(1.f/obf2::length(inbound));
            const float approachYaw=std::atan2(inbound.x,inbound.z)*57.29577951f;
            motion.orientation=obf2::rotationYawPitchRoll(approachYaw,-2.f,0.f);
            motion.position=start-inbound*295.f;
            motion.position.y=start.y+16.f;
            motion.angularVelocity={};
            motion.velocity=inbound*50.f+obf2::Vec3f{0,-2.7f,0};
            int touchdown=-1,lowered=-1,stable=0,bodyContacts=0;
            float firstDistance=0;
            for(int f=0;f<540;++f){
                const float speed=obf2::length(motion.velocity);
                const float altitude=motion.position.y-start.y;
                const float requestedPitch=touchdown>=0?0.f:(altitude<3.f?-.5f:2.8f);
                stick.y=std::clamp((craft.rotation.y-requestedPitch)*.15f,-.7f,.7f);
                advanceAircraftDrive(1.f/30.f,0.f,false,{},&stick);
                bodyContacts+=int(!chassis.hullContacts.empty());
                int touching=0;
                for(const auto& wheel:chassis.gear)touching+=wheel.contact.count>0;
                if(!gearCount() && lowered<0)lowered=f;
                if(touching && touchdown<0){
                    std::printf("JET TOUCH %s %d %.6f %.6f\n",name,f,speed,motion.velocity.y);
                    touchdown=f;firstDistance=obf2::dot(motion.position-start,inbound);
                    dumpDrawingPose("touchdown");
                    recordSeatCamera("touchdown");
                }
                stable=touching==int(chassis.gear.size())?stable+1:0;
                if(f%15==0)
                    std::printf("JET ROLLOUT %s %d %.6f %.6f %.6f %.6f %.6f %d %d %zu\n",name,f,
                        obf2::dot(motion.position-start,inbound),altitude,motion.velocity.y,speed,
                        craft.rotation.y,touching,int(gearCount()),chassis.hullContacts.size());
                if((touchdown>=0 && f-touchdown<10) || f==60 || f==180 || f==240 || f==420){
                    auto vector=[](obf2::Vec3f v){std::printf(" %.9g %.9g %.9g",v.x,v.y,v.z);};
                    std::printf("JET LANDING BODY %s %d",name,f);
                    vector(motion.position);vector(chassis.hullCorrection);
                    for(int k=0;k<3;k++)vector({motion.orientation.m[4*k],motion.orientation.m[4*k+1],motion.orientation.m[4*k+2]});
                    vector(motion.velocity);vector(motion.angularVelocity);
                    std::printf(" %zu\n",chassis.hullContacts.size());
                    for(size_t k=0;k<chassis.gear.size();++k){
                        const auto& wheel=chassis.gear[k];
                        const auto& spring=entry.spec.springs[k];
                        std::printf("JET LANDING WHEEL %s %d %s %u",name,f,spring.name.c_str(),wheel.contact.count);
                        vector(wheel.contact.normal);vector(wheel.contact.correction);vector(wheel.localOffset);
                        std::putchar('\n');
                    }
                    for(size_t j=0;j<entry.spec.joints.size();++j){
                        const auto& joint=entry.spec.joints[j];const auto& state=chassis.joints[j];
                        if(joint.kind==JetGearKind::LandingGear || joint.kind==JetGearKind::Steering)
                            std::printf("JET LANDING JOINT %s %d %s %.9g %.9g %.9g\n",name,f,joint.name.c_str(),
                                state.movement.axes[0].pitch,state.movement.axes[1].pitch,state.movement.axes[2].pitch);
                    }
                }
            }
            const float rollout=obf2::dot(motion.position-start,inbound)-firstDistance;
            const float finalSpeed=obf2::length(motion.velocity);
            if(lowered<0 || touchdown<lowered+60 || firstDistance< -200.f || firstDistance> -60.f ||
               stable<150 || bodyContacts!=0 || rollout<30.f || rollout>120.f || finalSpeed>.2f)
                throw std::runtime_error(std::string("Runway approach, wheel contact or rollout mismatch: ")+name);
            std::printf("JET LANDING PASS %s lowered=%d touchdown=%d finalWheelTicks=%d speed=%.6f\n",
                name,lowered,touchdown,stable,finalSpeed);
            std::printf("JET LANDING COUNTERS %s hull=%d first=%.5f\n",name,bodyContacts,firstDistance);
            recordSeatCamera("rollout");
            if(!selectVehicleSeat(1))throw std::runtime_error("Crew seat unavailable after runway rollout");
            recordSeatCamera("rollout");
            if(!selectVehicleSeat(0))throw std::runtime_error("Pilot seat unavailable after crew switch");
            recordSeatCamera("reseated");


            break;
        }
        if(!found)throw std::runtime_error(std::string("Missing Clean Sweep pilot aircraft ")+name);
    }
}
