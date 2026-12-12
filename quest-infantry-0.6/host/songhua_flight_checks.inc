void Bf2World::runSonghuaFlightChecks(bool inspectCrew,const FlightViewCapture& capture,const char* wheelAtlas){
    auto& s=*state_;
    beginRound();
    const auto point=std::find_if(s.round.flags().begin(),s.round.flags().end(),[](const auto& flag){return flag.definition().id==703;});
    if(s.round.flags().size()!=4 || point==s.round.flags().end() || point->owner()!=1 || armyName(1)!="ch" || armyName(2)!="us")
        throw std::runtime_error("Songhua stock Central Front owner, control points, or armies missing");
    std::string reason;
    if(!deploy({2,5,701},reason))throw std::runtime_error("West Perimeter deployment failed: "+reason);
    const auto site=std::find_if(s.assets.begin(),s.assets.end(),[](const auto& vehicle){
        return vehicle.templateName=="chthe_z8" && vehicle.controlPoint==703 && vehicle.spawner==36;
    });
    if(site==s.assets.end() || !site->driver || !site->driver->camera || site->driver->entries.empty() || site->driver->passengers.size()!=5)
        throw std::runtime_error("Songhua original Z-8 spawn, pilot, or crew missing");
    auto& sim=s.jetBodies.at(site->spawner);
    for(int tick=0;tick<600;++tick)advanceAircraftDrive(1.f/30.f,0,true);
    const auto& chassis=sim.chassis;
    std::printf("SONGHUA parked %s root %.8f %.8f %.8f wheels %u joints %zu rotors %zu hull %zu\n",site->templateName.c_str(),
                chassis.rigid.body.position.y,site->rotation.y,site->rotation.z,chassis.groundForces.count,
                chassis.helicopter.joints.size(),chassis.helicopter.visualRotors.size(),chassis.hullContacts.size());
    if(std::abs(chassis.rigid.body.position.y-172.871313f)>.0003f || std::abs(site->rotation.y+.185553f)>.01f ||
       std::abs(site->rotation.z+.001927f)>.01f)throw std::runtime_error("Z-8 did not settle on the original helipad");
    if(sim.spec.springs.size()!=3 || chassis.groundForces.count!=3 || !chassis.hullContacts.empty() || chassis.helicopter.visualRotors.size()!=2)
        throw std::runtime_error("Z-8 original parked gear or moving rotor model missing");
    verifyHelicopterLanding(size_t(site-s.assets.begin()),3,"SONGHUA",.20f,1400,50,inspectCrew,capture,2.8f,1450,wheelAtlas);
}
