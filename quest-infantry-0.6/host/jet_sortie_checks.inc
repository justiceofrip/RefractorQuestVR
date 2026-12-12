// Run a recorded BF2-VR controller sequence without restoring or replacing the vehicle state.
void Bf2World::verifyJetSortie(std::size_t asset, const obf2::Mat4& parked,
                              const std::string& recording, int liftoff) {
    auto& s=*state_;
    const auto& craft=s.assets.at(asset);
    const auto& chassis=s.jetBodies.at(craft.spawner).chassis;
    const auto& body=chassis.rigid.body;
    const obf2::Vec3f start{parked.m[12],parked.m[13],parked.m[14]};
    std::ifstream input(recording);
    std::string header;
    std::getline(input,header);
    if(header!="model ticks throttle yaw stickX stickY")
        throw std::runtime_error("Missing or invalid jet sortie controller recording");
    std::string name;
    float throttle,yaw,x,y;
    int frames,ticks=0,touchdown=-1,landings=0,stationary=0;
    unsigned previousWheels=0;
    float peakHeight=0,peakRadius=0;
    AircraftStickFrame stick{};
    while(input>>name>>frames>>throttle>>yaw>>x>>y) {
        if(frames<=0 || frames>30 || !std::isfinite(throttle+yaw+x+y) ||
           std::max({std::abs(throttle),std::abs(yaw),std::abs(x),std::abs(y)})>1.f)
            throw std::runtime_error("Invalid jet sortie control frame");
        if(name!=craft.templateName)continue;
        stick.x=x;stick.y=y;
        for(int frame=0;frame<frames;++frame,++ticks) {
            advanceAircraftDrive(1.f/30.f,throttle,false,{yaw,0,0},&stick);
            if(std::getenv("BF2_JET_RETURN_TRACE") && ticks >= (craft.templateName=="ruair_su34"?1000:1400)) {
                const auto& entry=s.jetBodies.at(craft.spawner);
                const auto& drives=s.jetDrives.at(craft.spawner);
                const int step=ticks;
                const auto* name=craft.templateName.c_str();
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
                    for(size_t j=0;j<entry.spec.joints.size();++j){
                        const auto& joint=entry.spec.joints[j];const auto& move=chassis.joints[j].movement;
                        if(joint.kind!=JetGearKind::LandingGear && joint.kind!=JetGearKind::Steering)continue;
                        std::printf("RETURN CONTROL %s %d %s %d %.9g %.9g %.9g %.9g %.9g %.9g\n",name,f,joint.name.c_str(),
                            move.raised,move.upTimer,move.downTimer,move.demand,move.axes[0].rate,move.axes[1].rate,move.axes[2].rate);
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
                const auto& boost=chassis.afterburner;
                std::printf("BOOST TICK %s %d %d 0 %d %.9g %d %.9g %.9g\n",name,step,int(occupiedSeat()==0),int(stick.boost),throttle,int(boost.reserve.sprinting),boost.reserve.stamina,boost.factor);
            }
            if(!chassis.hullContacts.empty() || occupiedSeat()!=0)
                throw std::runtime_error("Jet sortie struck the ground or lost the pilot");
            const auto delta=body.position-start;
            peakHeight=std::max(peakHeight,delta.y);
            peakRadius=std::max(peakRadius,std::hypot(delta.x,delta.z));
            const auto wheels=chassis.groundForces.count;
            if(wheels && !previousWheels) {
                if(touchdown<0)touchdown=ticks;
                ++landings;
            }
            previousWheels=wheels;
            if(wheels==chassis.gear.size() && obf2::length(body.velocity)<.4f) ++stationary;
            else stationary=0;
            const auto actual=obf2::translation(s.origin)*vehicleCamera();
            const auto expected=craft.transform()*craft.driver->camera.value();
            for(int k=0;k<16;++k)if(std::abs(actual.m[k]-expected.m[k])>.0003f)
                throw std::runtime_error("Jet sortie cockpit detached from the airframe");
        }
    }
    if(!input.eof())throw std::runtime_error("Unreadable jet sortie controller recording");
    const auto end=body.position-start;
    const auto& turned=body.orientation;
    const float forwardDot=parked.m[8]*turned.m[8]+parked.m[10]*turned.m[10];
    if(ticks<1200 || landings!=1 || stationary<150 || peakHeight<60.f || peakRadius<700.f ||
       forwardDot>-.95f || std::abs(end.y)>.2f || std::hypot(end.x,end.z)>245.f)
        throw std::runtime_error(std::string("Incomplete continuous jet return to runway: ")+craft.templateName);
    std::printf("JET SORTIE PASS %s liftoff=%d controllerTicks=%d touchdown=%d wheels=%u stationary=%d altitude=%.5f radius=%.5f finalSpeed=%.8f\n",
                craft.templateName.c_str(),liftoff,ticks,touchdown,previousWheels,stationary,peakHeight,peakRadius,obf2::length(body.velocity));
}
