void Bf2World::runSmokeFlightChecks(bool inspectCrew,const FlightViewCapture& capture){
    auto& s=*state_;
    for(bool captureOasis : {false, true}) {
    beginRound();
    const auto point=std::find_if(s.round.flags().begin(),s.round.flags().end(),[](const auto& flag){return flag.definition().id==301;});
    if(s.round.flags().size()!=4 || point==s.round.flags().end() || point->owner()!=1 || armyName(1)!="mec" || armyName(2)!="eu")
        throw std::runtime_error("Smoke Screen Oasis owner, control points, or armies missing");
    std::string reason;
    if(!deploy({2,5,304},reason))throw std::runtime_error("EU deployment failed: "+reason);
    if(std::any_of(s.assets.begin(),s.assets.end(),[](const auto& a){return a.spawner==4;}))
        throw std::runtime_error("Oasis helicopter spawned before its authored delay");
    // Start the capture fixture with the deployed EU soldier inside the authored flag radius.
    // Original conquest updates lower the MEC flag, pause the pad while neutral, and raise the EU flag.
    if(captureOasis)s.body.position=point->definition().position;
    std::vector<Enemy> capturers;
    if(captureOasis){
        const auto oil=std::find_if(s.round.flags().begin(),s.round.flags().end(),[](const auto& f){return f.definition().id==303;});
        if(oil==s.round.flags().end())throw std::runtime_error("Missing Oil Plant flag");
        Enemy mec{};mec.health=100;mec.team=1;mec.feet=oil->definition().position;capturers.push_back(mec);
    }
    int priorOwner=point->owner();
    bool sawNeutral=false;
    const auto pilotModel=captureOasis?"xpak2_tiger":"ahe_havoc";
    const auto padOccupied=[&](){return std::any_of(s.assets.begin(),s.assets.end(),[](const auto& v){return v.spawner==4;});};
    for(int tick=0;tick<4500 && !padOccupied();++tick){
        const auto head=renderedFeet();
        if(captureOasis){
            s.round.advance(1.f/30.f,s.body.position,true,capturers);
            s.spawnAvailableAssets(1.f/30.f);
        }else advanceEncounter(1.f/30.f,{head.x,head.y+1.65f,head.z});
        sawNeutral|=point->owner()==0;
        if(priorOwner!=point->owner() || padOccupied())
            std::printf("SMOKE PAD %s %d owner %d remaining %.5f\n",pilotModel,tick,point->owner(),s.padCountdown.at(4));
        priorOwner=point->owner();

    }
    if(captureOasis && (!sawNeutral || point->owner()!=2))
        throw std::runtime_error("Oasis did not pass through the original neutral and EU phases");
    const auto site=std::find_if(s.assets.begin(),s.assets.end(),[&](const auto& vehicle){
        return vehicle.templateName==pilotModel && vehicle.controlPoint==301 && vehicle.spawner==4;
    });
    if(site==s.assets.end() || !site->driver || !site->driver->camera || site->driver->entries.empty() || site->driver->passengers.size()!=1)
        throw std::runtime_error("Oasis original Mi-28 spawn, pilot, or crew missing");
    auto& sim=s.jetBodies.at(site->spawner);
    for(int tick=0;tick<600;++tick)advanceAircraftDrive(1.f/30.f,0,true);
    const auto& chassis=sim.chassis;
    std::printf("SMOKE parked %s root %.8f %.8f %.8f wheels %u joints %zu rotors %zu hull %zu\n",site->templateName.c_str(),
                chassis.rigid.body.position.y,site->rotation.y,site->rotation.z,chassis.groundForces.count,
                chassis.helicopter.joints.size(),chassis.helicopter.visualRotors.size(),chassis.hullContacts.size());
    const float expectedY=captureOasis?93.223881f:92.994553f;
    const float expectedPitch=captureOasis?-.598119f:-6.706477f;
    const float expectedRoll=captureOasis?.223301f:0.f;
    if(std::abs(chassis.rigid.body.position.y-expectedY)>.0003f || std::abs(site->rotation.y-expectedPitch)>.01f ||
       std::abs(site->rotation.z-expectedRoll)>.01f)throw std::runtime_error("Helicopter did not settle on the original helipad");
    const unsigned wheels=unsigned(sim.spec.springs.size());
    if(!wheels || chassis.groundForces.count!=wheels || !chassis.hullContacts.empty() || chassis.helicopter.visualRotors.size()!=2)
        throw std::runtime_error("Mi-28 original parked gear or moving rotor model missing");
    verifyHelicopterLanding(size_t(site-s.assets.begin()),wheels,"SMOKE",.20f,1260,150,inspectCrew,capture,2.8f,captureOasis?1480:1450);
    }
}
