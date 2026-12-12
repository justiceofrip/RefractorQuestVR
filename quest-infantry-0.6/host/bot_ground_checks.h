#pragma once

static void checkBotGround(const std::filesystem::path& data,const LevelChoice& map,const std::string& path){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Cannot read bot grounding map");
    Bf2World world;world.load(data.string(),origin,{},map);world.beginRound();
    std::string reason;
    for(const auto& flag:world.round().flags())
        if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason))break;
    require(!world.awaitingSpawn(),"Could not deploy");
    std::ofstream out(path);out<<std::setprecision(9);
    require(bool(out),"Cannot write actor trace");
    const auto& actors=world.encounter().enemies();
    require(actors.size()==15,"Missing single-player roster");
    std::vector<unsigned> life(actors.size(),~0u),ticks(actors.size());
    unsigned moving=0,grounded=0,staticMatches=0,staticSamples=0;
    for(unsigned frame=0;frame<672;++frame){
        auto head=world.renderedFeet();head.y+=1.6f;
        const float dt=frame<420?1.f/30.f:frame<660?1.f/120.f:.1f;
        world.advanceEncounter(dt,head);
        for(size_t i=0;i<actors.size();++i){
            const auto& actor=actors[i];
            const auto step=world.botGroundForChecks(i);
            if(!step)continue;
            if(life[i]==actor.lifeId){
                require(step->ticks>=ticks[i],"Actor physics clock reversed");
                if(frame>=420 && frame<660)require(step->ticks-ticks[i]<=1,"Duplicate sub-tick actor physics");
                if(frame>=660)require(step->ticks-ticks[i]==3,"Dropped a catch-up actor physics tick");
            }
            const bool changed=life[i]!=actor.lifeId || step->ticks!=ticks[i];
            life[i]=actor.lifeId;ticks[i]=step->ticks;
            if(!changed)continue;
            const auto& p=actor.feet;const auto& v=actor.horizontalVelocity;
            require(std::isfinite(p.x+p.y+p.z+v.x+v.z) && v.y==0,"Invalid bot motion");
            const auto& surface=step->lastSurface;
            const unsigned source=unsigned(surface.source);
            out<<frame<<" "<<i<<" "<<actor.lifeId<<" "<<step->ticks<<" "<<actor.strideDistance<<" "
               <<p.x<<" "<<p.y<<" "<<p.z<<" "<<step->terrainHeight<<" "<<actor.speed<<" "
               <<step->grounded<<" "<<step->swimming<<" "<<source<<" "<<surface.material<<" "
               <<surface.position.x<<" "<<surface.position.y<<" "<<surface.position.z<<" "<<step->staticMatch<<"\n";
            if(actor.speed>.3f){++moving;if(step->grounded)++grounded;}
            if(source==2){++staticSamples;staticMatches+=step->staticMatch;}
        }
    }
    require(moving>1000 && grounded>moving/2,"Normal bots failed to travel on the loaded map");
    std::cout<<"Bot ground replay: moving "<<moving<<", grounded "<<grounded
             <<", static material matches "<<staticMatches<<" of "<<staticSamples<<"\n";
}

static void checkBotConquest(const std::filesystem::path& data,const LevelChoice& map,const char* path){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Cannot read single-player map");
    Bf2World world;world.load(data.string(),origin,{},map);world.beginRound();
    std::string reason;
    for(const auto& flag:world.round().flags())
        if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason))break;
    require(!world.awaitingSpawn(),"Could not deploy");
    std::vector<int> owners;
    for(const auto& flag:world.round().flags())owners.push_back(flag.owner());
    std::ofstream route;
    if(path){route.open(path);require(bool(route),"Cannot write bot route trace");}
    unsigned changes=0,lives=0,elapsed=0;
    for(;elapsed<3600 && !world.round().winner();++elapsed){
        auto head=world.renderedFeet();head.y+=1.6f;world.advanceEncounter(1.f,head);
        const auto& flags=world.round().flags();
        for(size_t i=0;i<flags.size();++i){
            if(owners[i]!=flags[i].owner())++changes;
            owners[i]=flags[i].owner();
        }
        unsigned index=0;
        for(const auto& bot:world.encounter().enemies()){
            lives=std::max(lives,bot.lifeId);
            if(path && elapsed%30==0){
                const auto p=bot.feet;
                const auto target=bot.waypoint<bot.path.size()?bot.path[bot.waypoint]:p;
                route<<elapsed<<" "<<index<<" "<<bot.team<<" "<<bot.lifeId<<" "<<bot.health<<" "
                     <<bot.goal<<" "<<bot.waypoint<<" "<<bot.path.size()<<" "<<p.x<<" "<<p.y<<" "<<p.z
                     <<" "<<target.x<<" "<<target.y<<" "<<target.z<<" "<<bot.speed<<" "<<changes<<"\n";
            }
            ++index;
        }
        if(path && elapsed%30==0)route.flush();
    }
    std::cout<<"Bot round "<<map.folder<<": winner "<<world.round().winner()<<", changes "<<changes
             <<", highest bot life "<<lives<<", elapsed "<<elapsed<<" s\n";
    require(world.round().winner()!=0,"Normal single-player match did not finish");
    require(changes>=2 && lives>0,"No bot capture, death and respawn in normal match");
}
