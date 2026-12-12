#pragma once

static void checkSoldierSurfaceGates(const char* input) {
    using Surface=obf2::server::SoldierAudioSurface;
    std::ifstream samples(input);require(bool(samples),"Missing native callback samples");
    bool terrain,notified;obf2::Vec3f velocity;float depth;int material;size_t count=0;
    while(samples>>terrain>>depth>>velocity.x>>velocity.y>>velocity.z>>material>>notified){
        Surface result;
        if(terrain && depth<=0)result.terrain({2,11,7},velocity);
        if(!terrain && depth<0)result.mesh({2,11,7},material,true,velocity);
        require((result.source!=Surface::Source::Unset)==notified,"Wrong native contact gate");
        if(notified && !terrain)require(result.material==material,"Wrong native callback material");
        ++count;
    }
    require(count>100,"Too few original contact cases");
    std::cout<<"Compared "<<count<<" original soldier contact notifications.\n";
}

static void checkSoldierSurfaceWalk(const std::filesystem::path& data,const LevelChoice& map,
                                   const char* output,bool deploy) {
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing soldier surface scene");
    Bf2World world;world.load(data.string(),origin,{},map);
    std::ofstream samples(output);require(bool(samples),"Cannot open soldier surface output");
    samples<<std::setprecision(9);
    require(!world.localFootstepSurface(),"Reset retained a previous surface");
    if(deploy){
        world.beginRound();
        std::string reason;
        bool deployed=false;
        for(const auto& flag:world.round().flags())
            if(flag.owner()==2 && world.deploy({2,0,flag.definition().id},reason)){deployed=true;break;}
        require(deployed && !world.awaitingSpawn(),"Failed to deploy on original map");
    }
    for(unsigned tick=0;tick<600;++tick){
        float heading=float(tick/150)*1.5707963f;
        world.advance(1.f/30,1,0,heading,tick%150==40,false);
        const auto surface=world.localFootstepSurface();
        if(!surface)continue;
        auto feet=world.toGame(world.renderedFeet());
        samples<<tick<<" "<<feet.x<<" "<<feet.y<<" "<<feet.z<<" "<<int(surface->source)
               <<" "<<surface->position.x<<" "<<surface->position.y<<" "<<surface->position.z
               <<" "<<surface->material<<"\n";
    }
    world.reset();
    require(!world.localFootstepSurface(),"Reset retained an in-round surface");
}
