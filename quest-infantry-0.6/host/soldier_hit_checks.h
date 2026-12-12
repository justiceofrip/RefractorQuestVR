#pragma once
static void checkIncomingHits(const SoldierHitProfile& light,const SoldierHitProfile& heavy,
                              const SoldierDamageMaterials& materials){
    Encounter combat;
    Encounter::KitHitProfiles profiles{};
    for(int team:{1,2})profiles[team].fill(&light);
    profiles[2][2]=&heavy;
    combat.setSoldierCollision(profiles,materials);
    Encounter::BotKitWeapons weapons{};
    auto& rifle=weapons[1][0][0];
    rifle.damage=20;rifle.velocity=20;rifle.lifetime=2;rifle.capacity=1;rifle.magazines=1;
    rifle.rpm=60;rifle.aiMinRange=0;rifle.aiMaxRange=50;rifle.projectileMaterial=38;
    // Aim at a remote point for one tick, then move the tracked player into the
    // projectile's path. This separates the chosen ray from AI target selection.
    auto trial=[&](unsigned kit,float eyeHeight,float x,float y,float expectedDamage,bool cover){
        const float yaw=-.827f;
        Vec3f feet{33,5,-71};
        auto at=[&](float z){return feet+transformDirection(rotationY(yaw),{x,y,z});};
        Enemy shooter;shooter.feet=at(5)-Vec3f{0,1.4f,0};
        combat.startConquest({shooter},weapons);
        PlayerHitPose pose{kit,yaw};
        auto tick=[&](Vec3f position,float height){
            return combat.advanceConquest(.05f,position,height,true,[](auto,auto){return true;},
                [](auto,int){return std::vector<Vec3f>{};},0,
                [](const Enemy& e){return std::pair{0,e.feet};},
                [&](auto,auto){return cover?MaterialContact{.5f,4}:MaterialContact{};},pose);
        };
        auto first=tick(at(-10)-Vec3f{0,standingTrackingHeight*.65f,0},standingTrackingHeight);
        require(first.shots.size()==1 && combat.health()==100,"Incoming test projectile failed to launch");
        unsigned contacts=0;
        for(int i=0;i<15;++i){
            auto frame=tick(feet,eyeHeight);
            for(const auto& contact:frame.impacts){
                ++contacts;
                require(contact.projectile==38 && contact.surface>=0,"Incorrect incoming impact material");
                require(std::abs(materials.multiplier(38,contact.surface)*20-expectedDamage)<.001f,
                        "Incoming audio and damage selected different body regions");
                auto sound=materials.contactSounds().at({contact.projectile,contact.surface});
                require(sound==(contact.surface==23?"S_Impact_Kevlar_Vest":"S_Impact_Flesh"),"Wrong incoming impact sound");
                auto local=transformDirection(rotationY(-yaw),contact.point-feet);
                require(std::abs(local.x-x)<.001f && std::abs(local.y-y)<.001f && std::abs(local.z)<.8f,
                        "Impact sound was placed away from the hit");
            }
        }
        if(cover){
            require(first.impacts.size()==1 && !first.impacts[0].soldier && first.impacts[0].surface==4 &&
                    first.impacts[0].projectile==38,"Incoming shot did not stop once at the intervening surface");
        }else require(first.impacts.empty(),"Incoming impact played before contact");
        require(contacts==(expectedDamage>0?1u:0u),"Duplicate or missing soldier impact, or audible miss");
        require(combat.enemies()[0].shots==1,"Unexpected follow-up projectile in local hit test");
        if(std::abs(combat.health()-(100-expectedDamage))>.001f)
            throw std::runtime_error("Local projectile damage: kit="+std::to_string(kit)+" eye="+std::to_string(eyeHeight)+
                " x="+std::to_string(x)+" y="+std::to_string(y)+" got="+std::to_string(100-combat.health())+
                " expected="+std::to_string(expectedDamage));
    };
    const float crouched=standingTrackingHeight+light.cameraY[1]-light.cameraY[0];
    const float prone=standingTrackingHeight+light.cameraY[2]-light.cameraY[0];
    trial(0,standingTrackingHeight,.09f,1.44f,60,false);
    trial(0,standingTrackingHeight,0,1.08f,20,false);
    trial(2,standingTrackingHeight,0,1.08f,13.2f,false);
    trial(2,standingTrackingHeight,.16f,.28f,14,false);
    trial(2,standingTrackingHeight,-.18f,1.48f,0,false);
    trial(2,standingTrackingHeight,.09f,1.44f,0,true);
    trial(0,crouched,.03f,.91f,60,false);
    trial(0,crouched,.09f,1.44f,0,false);
    trial(2,prone,.05f,.33f,60,false);
    trial(2,prone,.03f,.91f,0,false);
}
static void checkBotStances(const SoldierHitProfile& profile,const SoldierDamageMaterials& materials){
    if(!profile.visuallyPosed)return; // Older packs contain standing-only visual data.
    Encounter combat;
    Encounter::KitHitProfiles profiles{};
    for(int team:{1,2})profiles[team].fill(&profile);
    combat.setSoldierCollision(profiles,materials);
    combat.setBotPoseSpeeds(3.9f,2.f,.8f);
    Encounter::BotKitWeapons weapons{};
    for(int team:{1,2}){
        auto& item=weapons[team][0][0];
        item.capacity=60;item.magazines=1;item.rpm=60;item.aiMaxRange=50;
        item.aiFiringPose=team==1?BotSoldierPose::Lying:BotSoldierPose::Crouching;
    }
    Enemy ally,opponent;ally.team=2;opponent.feet.z=20;
    combat.startConquest({ally,opponent},weapons);
    auto tick=[&](bool visible){
        combat.advanceConquest(.05f,{},1.65f,false,[&](auto,auto){return visible;},
            [](auto position,int){return std::vector<Vec3f>{position+Vec3f{40,0,0}};},3.9f,
            [](const Enemy& e){return std::pair{3,e.feet+Vec3f{40,0,0}};},
            [](auto,auto){return MaterialContact{0,4};});
    };
    tick(true);
    require(combat.enemies()[0].pose==BotSoldierPose::Crouching && combat.enemies()[1].pose==BotSoldierPose::Lying,
            "Engaged bot did not select its active item's authored posture");
    require(std::abs(combat.enemies()[0].speed-2)<.001f && std::abs(combat.enemies()[1].speed-.8f)<.001f,
            "Posed bots moved at standing speed");
    for(int i=0;i<20;++i)tick(false);
    for(const auto& actor:combat.enemies())require(actor.pose==BotSoldierPose::Standing && std::abs(actor.speed-3.9f)<.001f,
            "Bot failed to resume standing locomotion after losing its engagement");
    for(float changeY:{3.f,-3.f}){
        Enemy moving;combat.startConquest({moving},weapons);
        const Vec3f goal{0,changeY,4};
        combat.advanceConquest(.05f,{},1.65f,false,[](auto,auto){return false;},
            [&](auto,int){return std::vector<Vec3f>{goal};},3.9f,[&](const Enemy&){return std::pair{1,goal};},
            [](auto,auto){return MaterialContact{0,4};});
        const auto& actor=combat.enemies()[0];
        require(std::abs(actor.speed-3.12f)<.00001f && std::abs(actor.strideDistance-.156f)<.00001f &&
                std::abs(actor.walkDistance-.195f)<.00001f,"Soldier stride included vertical motion on a slope");
    }
}
static void checkProneTransition(const SoldierHitProfile& profile,const SoldierDamageMaterials& materials){
    if(!profile.proneFrames)return;
    Encounter combat;
    Encounter::KitHitProfiles profiles{};
    for(int team:{1,2})profiles[team].fill(&profile);
    combat.setSoldierCollision(profiles,materials);
    Encounter::BotKitWeapons weapons{};
    auto& item=weapons[1][0][0];
    item.capacity=30;item.magazines=1;item.rpm=60;item.aiMaxRange=80;item.aiFiringPose=BotSoldierPose::Lying;
    combat.startConquest({Enemy{}},weapons);
    auto tick=[&](bool engaged){
        combat.advanceConquest(1/profile.proneFps,{0,0,20},1.65f,engaged,[](auto,auto){return true;},
            [](auto,int){return std::vector<Vec3f>{};},3.9f,[](const Enemy& e){return std::pair{1,e.feet};},
            [](auto,auto){return MaterialContact{0,4};});
        return combat.enemies()[0].postureChange;
    };
    for(bool down:{true,false}){
        for(unsigned f=0;f<profile.proneFrames;++f){
            auto change=tick(down);
            auto expected=down?f:profile.proneFrames-1-f;
            require(change.active && std::abs(change.frame-expected)<1e-4f,"Missing or wrapped prone transition frame");
            float weight=down || !profile.reverseFade?1.f:std::min(f/(profile.proneFps*profile.reverseFade),1.f);
            require(std::abs(change.weight-weight)<1e-4f,"Reverse transition ignored its original fade");
            change.weight=1;
            for(size_t bone=0;bone<profile.bones.size();++bone){
                auto segment=profile.frames[(profile.stances*2*profile.loopLength+expected)*profile.bones.size()+bone];
                auto point=(segment.start+segment.end)*.5f;
                auto hit=profile.trace(point,point,{},0,0,0,0,0,change);
                require(hit.fraction==0,"Prone transition disconnected from posed hit volumes");
            }
        }
        require(!tick(down).active,"Prone transition continued past its last sample");
    }
    for(unsigned ticks=0;ticks<30 && !combat.enemies()[0].postureChange.active;ticks++)tick(true);
    tick(true);
    auto interrupted=tick(true);
    auto resumed=tick(false);
    const bool restarted=profile.proneClips[1].frames>0;
    require(interrupted.active && resumed.active &&
            (restarted?(resumed.frame==profile.proneFrames-1 && resumed.weight==0.f):
                       (interrupted.frame==resumed.frame && resumed.weight==1.f)),
            "Interrupted prone move failed to start the expected exit");
    if(!restarted)return;
    using D=ProneDirection;
    Enemy slow;slow.horizontalVelocity={0,0,1.5f};slow.speed=1.5f;
    combat.startConquest({slow},weapons);
    auto slowEntry=tick(true);
    require(slowEntry.active && slowEntry.direction==D::Still,"Third-person slow movement used a first-person speed scale");
    require(soldierProneDirection(2,0,1)==D::Still && soldierProneDirection(2.01f,.5f,-.5f)==D::Forward &&
            soldierProneDirection(3,-.501f,0)==D::Left && soldierProneDirection(3,.501f,0)==D::Right &&
            soldierProneDirection(3,.7f,-.7f)==D::Backward,"PC prone selection threshold or direction priority");
    const std::array<Vec3f,4> velocities{{{0,0,3},{0,0,-3},{-3,0,0},{3,0,0}}};
    for(unsigned i=0;i<velocities.size();++i){
        Enemy actor;actor.horizontalVelocity=velocities[i];actor.speed=3;
        combat.startConquest({actor},weapons);
        const auto direction=static_cast<D>(i+1);
        const auto& clip=profile.proneClips[i+1];
        for(unsigned f=0;f<clip.frames;++f){
            const auto change=tick(true);
            require(change.active && change.direction==direction && std::abs(change.frame-f)<1e-4f,
                    "AI failed to finish its selected directional prone clip");
            const float weight=clip.fade?std::min(f/(profile.proneFps*clip.fade),1.f):1.f;
            require(std::abs(change.weight-weight)<1e-4f,"Moving prone fade time changed");
            if(weight<1)continue;
            for(size_t bone=0;bone<profile.bones.size();++bone){
                auto seg=profile.frames[(profile.stances*2*profile.loopLength+clip.offset+f)*profile.bones.size()+bone];
                auto point=(seg.start+seg.end)*.5f;
                require(profile.trace(point,point,{},0,0,0,0,0,change).fraction==0,"Moving transition collision lost its skeleton");
            }
        }
        require(!tick(true).active,"Directional prone clip repeated after completion");
    }
    combat.startConquest({Enemy{}},weapons);
    auto advanceRoute=[&](bool present){
        combat.advanceConquest(1/profile.proneFps,{0,0,20},1.65f,present,[](auto,auto){return true;},
            [](Vec3f,int){return std::vector<Vec3f>{{0,0,40}};},3.9f,
            [](const Enemy&){return std::pair{1,Vec3f{0,0,40}};},[](auto,auto){return MaterialContact{0,4};});
    };
    advanceRoute(false);
    require(combat.enemies()[0].feet.z>0,"Moving prone fixture did not start on the objective route");
    for(unsigned tick=0;tick<30 && !combat.enemies()[0].postureChange.active;++tick)advanceRoute(true);
    auto entry=combat.enemies()[0];
    require(entry.postureChange.active && entry.postureChange.direction==D::Forward,"Objective route failed to enter native run-forward prone motion");
    advanceRoute(true);
    require(combat.enemies()[0].feet.z>entry.feet.z && combat.enemies()[0].postureChange.frame==1,
            "Moving prone motion lost its route or animation clock");
}
static void checkSoldierHits(const std::string& directory) {
    SoldierDamageMaterials materials;
    materials.load(directory+"/materialManagerSettings.con");
    require(std::abs(materials.multiplier(38,23)-.66f)<.0001f && materials.multiplier(38,24)==1.f &&
            materials.multiplier(38,25)==3.f && std::abs(materials.multiplier(38,77)-.7f)<.0001f,
            "Original small arms body materials differ");
    require(materials.multiplier(39,25)==1.5f && std::abs(materials.multiplier(41,23)-.52f)<.0001f,
            "Projectile types share a generic body modifier");
    unsigned inside=0;
    for(std::string side:{"mec","us"}){
        auto profiles=readSoldierHitProfiles(directory+"/"+side+"-medic.hitposes");
        checkBotStances(profiles.at(side+"_light_soldier"),materials);
        checkProneTransition(profiles.at(side+"_light_soldier"),materials);
        checkIncomingHits(profiles.at(side+"_light_soldier"),profiles.at(side+"_heavy_soldier"),materials);
        for(std::string weight:{"light","heavy"}){
            const auto& profile=profiles.at(side+"_"+weight+"_soldier");
            require(profile.stances==3 && profile.bones.size()==11 && profile.frames.size()==(288+profile.extraFrames)*11,"Missing native animated collision volumes");
            for(float s:{0.f,.5f,1.f,1.5f,2.f}){
                auto a=unsigned(s),b=std::min(a+1,2u);
                auto h=profile.cameraY[a]+(s-a)*(profile.cameraY[b]-profile.cameraY[a]);
                require(std::abs(profile.trackedStance(h-profile.cameraY[0])-s)<.00001f,"Incorrect calibrated stance");
            }
            require(profile.trackedStance(2)==0 && profile.trackedStance(-2)==2,"Tracking extremes escaped pose range");
            int torso=weight=="heavy"?23:24;
            for(size_t bone=0;bone<profile.bones.size();++bone){
                const auto& definition=profile.bones[bone];
                for(unsigned frame=0;frame<288;++frame){
                    auto s=profile.frames[frame*profile.bones.size()+bone];
                    Vec3f middle=(s.start+s.end)*.5f;
                    unsigned stance=frame/96;
                    float speed=profile.sampleSpeeds[stance];
                    float phase=float(frame%48)/48;
                    auto hit=profile.trace(middle,middle,{},0,phase*profile.cycles[stance*2],
                        phase*profile.cycles[stance*2+1],(frame%96)>=48?speed:0.f,float(stance));
                    require(hit.fraction==0,"A bone centre missed its own animated collision pose");
                    if(definition.name=="head")require(hit.material==25,"Animated head uses the wrong material");
                    ++inside;
                }
            }
            // External rays at the standing idle pose, also tested in translated/rotated space.
            for(float yaw:{0.f,1.5707963f,-.827f}){
                Vec3f feet{33,5,-71};
                auto sample=[&](float x,float y){
                    auto at=[&](float z){return feet+transformDirection(rotationY(yaw),{x,y,z});};
                    return profile.trace(at(-5),at(5),feet,yaw,0,0,0);
                };
                require(sample(.09f,1.44f).material==25,"Standing head ray");
                require(sample(0,1.08f).material==torso,"Standing torso armour ray");
                require(sample(.16f,.28f).material==77,"Standing lower leg ray");
                require(sample(-.18f,1.48f).fraction>1,"Open space beside the head stopped a shot");
            }
        }
    }
    std::cout<<"SOLDIER HIT PASS "<<inside<<" animated bone centres, four armour profiles, three stances, 20 incoming projectile trials, rotated rays and original material responses\n";
}
static void checkSoldierVoiceEvents(){
    Encounter test;
    Enemy victim,medic;victim.team=medic.team=2;victim.kit=3;medic.kit=5;
    test.startConquest({victim,medic},{});
    test.hurtBot(0,100,0);test.hurtBot(0,100,0);
    auto events=test.takeVoices();
    require(events.size()==1 && events[0].type==SoldierVoice::Death && !events[0].local && events[0].kit==3,
            "Repeated bot death voice or wrong kit");
    require(test.reviveBot(0,2,100),"Bot voice revive setup");
    require(!test.reviveBot(0,2,100),"Repeated bot revive");
    test.hurtPlayer(5,1,{1,2,3});
    test.hurtPlayer(100,1,{1,2,3});
    test.hurtPlayer(100,1,{1,2,3});
    require(test.revivePlayer(2,100),"Player voice revive setup");
    events=test.takeVoices();
    require(events.size()==4 && events[0].type==SoldierVoice::Revive && !events[0].local &&
            events[1].type==SoldierVoice::Injury && events[2].type==SoldierVoice::Death &&
            events[3].type==SoldierVoice::Revive && events[3].local && events[3].feet.y==2,"Incorrect injury/death/revive audio sequence");
    test.voluntaryDeath({3,2,1});events=test.takeVoices();
    require(events.size()==1 && events.front().feet.x==3 && events.front().type==SoldierVoice::Death,
            "Voluntary death voice missing");
    test.reset();require(test.takeVoices().empty(),"Old soldier voice leaked into next round");
}
