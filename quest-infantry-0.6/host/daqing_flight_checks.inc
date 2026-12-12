void Bf2World::runBaseHelicopterChecks(bool inspectCrew,const FlightViewCapture& capture){
    auto& s=*state_;
    struct AircraftReference {
        int controlPoint;
        unsigned spawner;
        float height,pitch,roll;
    };
    struct Bases {
        const char* label;
        AircraftReference team1,team2;
    };
    constexpr Bases daqing{"DAQING",{1702,15,159.505277f,.602798f,-.005122f},{1701,4,145.639714f,-.236903f,-.099929f}};
    constexpr Bases dragon{"DRAGON",{701,2,102.608274f,.602821f,-.005110f},{704,22,59.321854f,-.236854f,-.100982f}};
    const auto level=obf2::normalizeAssetPath(s.level.name);
    if(level!="daqing_oilfields" && level!="dragon_valley")throw std::runtime_error("Unsupported helicopter base pair");
    const auto& bases=level=="dragon_valley"?dragon:daqing;
    for(int side:{2,1}){
        beginRound();
        if(armyName(1)!="ch" || armyName(2)!="us" || controlPointFlag(0)!=11 || controlPointFlag(1)!=14 || controlPointFlag(2)!=12)
            throw std::runtime_error("Army or flag differs from the original level");
        const bool china=side==1;
        const char* model=china?"ahe_z10":"ahe_ah1z";
        const auto& reference=china?bases.team1:bases.team2;
        const auto point=std::find_if(s.round.flags().begin(),s.round.flags().end(),[&](const auto& cp){return cp.definition().id==reference.controlPoint;});
        if(point==s.round.flags().end() || point->owner()!=side)throw std::runtime_error("Original helicopter base owner missing");
        std::string reason;
        if(!deploy({2,5,bases.team2.controlPoint},reason))throw std::runtime_error("US deployment at the original base failed: "+reason);
        const auto found=std::find_if(s.assets.begin(),s.assets.end(),[&](const auto& a){return a.templateName==model && a.controlPoint==reference.controlPoint && a.spawner==reference.spawner;});
        if(found==s.assets.end())throw std::runtime_error("Original initial helicopter spawn is missing");
        const auto i=std::size_t(found-s.assets.begin());
        auto& craft=s.assets[i];
        auto& sim=s.jetBodies.at(craft.spawner);
        const auto& body=sim.chassis.rigid.body;
        const unsigned wheels=side==2?4u:3u;
        for(int t=0;t<600;++t)advanceAircraftDrive(1.f/30.f,0,true);
        std::printf("%s parked %s spawner %zu root %.8f %.8f %.8f side %d wheels %u/%u joints %zu rotors %zu hull %zu\n",
                    bases.label,model,craft.spawner,body.position.y,craft.rotation.y,craft.rotation.z,side,
                    sim.chassis.groundForces.count,wheels,sim.chassis.helicopter.joints.size(),sim.chassis.helicopter.visualRotors.size(),sim.chassis.hullContacts.size());
        if(std::abs(body.position.y-reference.height)>.0003f || std::abs(craft.rotation.y-reference.pitch)>.01f ||
           std::abs(craft.rotation.z-reference.roll)>.01f || sim.chassis.groundForces.count!=wheels || !sim.chassis.hullContacts.empty())
            throw std::runtime_error("Base helicopter contact manifold is incomplete");
        if(!craft.driver || craft.driver->entries.empty() || !craft.driver->camera)
            throw std::runtime_error("Base helicopter is missing the pilot entry or camera");
        if(sim.spec.springs.size()!=wheels || sim.chassis.helicopter.visualRotors.size()!=2)
            throw std::runtime_error("Original helicopter wheels or twin rotor mounts missing");
        verifyHelicopterLanding(i,wheels,bases.label,.20f,1400,50,inspectCrew,capture,level=="dragon_valley"?4.f:2.8f);
    }
}
