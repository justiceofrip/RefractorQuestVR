#include "encounter.h"
#include "weapon_state.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
using namespace obf2;
float capsuleFraction(Vec3f from,Vec3f to,Vec3f feet,float radius,float height){
    // Segment against vertical capsule, including the two hemispheres.
    // Continuous sweep: a 1000 m/s projectile cannot skip a thin target.
    if(radius<=0||height<radius*2)return 2;
    Vec3f a=feet+Vec3f{0,radius,0},b=feet+Vec3f{0,height-radius,0},d=to-from;
    Vec3f closest{feet.x,std::clamp(from.y,a.y,b.y),feet.z};
    if(dot(from-closest,from-closest)<=radius*radius)return 0;
    float best=2;
    auto accept=[&](float t){if(std::isfinite(t)&&t>=0&&t<=1)best=std::min(best,t);};
    const float aa=d.x*d.x+d.z*d.z;
    const Vec3f p=from-a;
    const float bb=2*(p.x*d.x+p.z*d.z),cc=p.x*p.x+p.z*p.z-radius*radius;
    const float discriminant=bb*bb-4*aa*cc;
    if(aa>1e-12f&&discriminant>=0){float t=(-bb-std::sqrt(discriminant))/(2*aa);float y=from.y+t*d.y;if(y>=a.y&&y<=b.y)accept(t);}
    const float length2=dot(d,d);
    if(length2>1e-12f)for(auto center:{a,b}){
        Vec3f v=from-center;float k=dot(v,d),q=k*k-length2*(dot(v,v)-radius*radius);
        if(q>=0)accept((-k-std::sqrt(q))/length2);
    }
    return best;
}
void Encounter::configure(const std::vector<Vec3f>& positions,float hp,float damage,unsigned waves){
    if(positions.empty()||positions.size()>8||!std::isfinite(hp)||hp<=0||!std::isfinite(damage)||damage<=0||waves<1||waves>10)throw std::runtime_error("Invalid encounter configuration");
    for(auto p:positions)if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))throw std::runtime_error("Invalid enemy spawn");
    initialSpawns=positions;waveLimit=waves;
    maxHealth=hp;shotDamage=damage;reset();
}
void Encounter::navigation(RoutePlanner p,MotionResolver m,SpawnSelector s){planner=std::move(p);motion=std::move(m);spawns=std::move(s);}
void Encounter::spawn(const std::vector<Vec3f>& positions){
    actors.assign(positions.size(),{});++spawnGeneration;
    for(size_t i=0;i<actors.size();i++){auto& e=actors[i];e.feet=positions[i];e.health=maxHealth;e.cooldown=1.2f+float(i)*.7f;e.think=float(i)*.15f;e.patrol=unsigned((i+1)%positions.size());}
    killed=0;
}
void Encounter::reset(){
    conquest=false;downs.clear();voices.clear();combatants.clear();fired.clear();spawn(initialSpawns);playerHealth=maxHealth;state=EncounterPhase::Practice;stateTime=hurt=0;received=totalKilled=0;currentWave=1;
}
void Encounter::start(){reset();state=EncounterPhase::Countdown;stateTime=3;}
bool Encounter::heal(float amount){
    if(!alive() || playerHealth>=maxHealth || !(amount>0) || !std::isfinite(amount))return false;
    playerHealth=std::min(maxHealth,playerHealth+amount);
    return true;
}
bool Encounter::respawn(){
    if(state!=EncounterPhase::Dead)return false;
    playerHealth=maxHealth;hurt=0;state=EncounterPhase::Countdown;stateTime=3;
    pause();return true;
}
void Encounter::pause(){for(auto& e:actors){e.windup=0;e.speed=0;e.horizontalVelocity={};e.cooldown=std::max(e.cooldown,1.f);}}
void Encounter::setSoldierCollision(KitHitProfiles profiles,const SoldierDamageMaterials& materials){
    for(int team:{1,2})for(auto* profile:profiles[team])
        if(!profile)throw std::runtime_error("Missing soldier collision profile");
    hitProfiles=profiles;damageMaterials=&materials;
}
MaterialContact Encounter::traceActor(size_t index,Vec3f from,Vec3f to)const{
    const auto& e=actors[index];
    if(auto* profile=hitProfiles.at(e.team).at(e.kit)){
        auto stance=e.animationStance();
        return profile->trace(from,to,e.feet,e.yaw,e.age+float(index)*.23f,e.strideDistance,
            e.walkBlend*profile->sampleSpeeds[stance],float(stance),e.postureChange);
    }
    // The isolated combat-rule fixture intentionally supplies no game archives.
    return {capsuleFraction(from,to,e.feet,.25f,1.7f),-1};
}
static void updateWalkBlend(Enemy& actor,float elapsed,float sampleSpeed=1.5f){
    float target=std::clamp(actor.speed/sampleSpeed,0.f,1.f);
    actor.walkBlend+=(target-actor.walkBlend)*(-std::expm1(-elapsed*12));
}
static void recordMovement(Enemy& actor,Vec3f next,float dt){
    const auto delta=next-actor.feet;
    const auto planar=Vec3f{delta.x,0,delta.z};
    const float horizontal=length(planar);
    actor.feet=next;
    actor.walkDistance+=length(delta);
    actor.strideDistance+=horizontal;
    actor.horizontalVelocity=planar*(1.f/dt);
    actor.speed=horizontal/dt;
}
EnemyHit Encounter::trace(Vec3f from,Vec3f to,float wallFraction)const{
    EnemyHit hit;hit.point=to;
    if(state!=EncounterPhase::Fighting)return hit;
    for(size_t i=0;i<actors.size();i++)if(actors[i].health>0 && (conquest||actors[i].team==1)){
        auto contact=traceActor(i,from,to);float fraction=contact.fraction;
        // A coincident wall wins: never award a hit through cover.
        if(fraction<wallFraction&&fraction<=1&&(hit.index<0||fraction<hit.fraction)){hit={int(i),fraction,from+(to-from)*fraction,contact.material};}
    }return hit;
}
bool Encounter::damage(int index,float amount){
    if((state!=EncounterPhase::Fighting&&!conquest)||index<0||size_t(index)>=actors.size()||!std::isfinite(amount)||amount<=0||actors[index].health<=0)return false;
    if(conquest)return hurtBot(size_t(index),amount,0);
    auto& e=actors[index];e.health=std::max(0.f,e.health-amount);
    if(e.health==0){++killed;++totalKilled;e.windup=e.speed=0;e.path.clear();if(!conquest && killed==actors.size()){state=currentWave<waveLimit?EncounterPhase::Intermission:objectiveRequired?EncounterPhase::Secure:EncounterPhase::Won;stateTime=currentWave<waveLimit?6.f:0.f;}}
    return true;
}
void Encounter::moveEnemy(size_t index,float dt,Vec3f playerFeet,bool visible){
    auto& e=actors[index];e.speed=0;e.horizontalVelocity={};if(!planner||!motion)return;
    e.memory=std::max(0.f,e.memory-dt);e.think=std::max(0.f,e.think-dt);
    if(visible){e.lastSeen=playerFeet;e.memory=8;}
    EnemyBehavior mode=visible?(length(playerFeet-e.feet)<=12?EnemyBehavior::Attack:EnemyBehavior::Approach):(e.memory>0?EnemyBehavior::Investigate:EnemyBehavior::Patrol);
    if(mode!=e.behavior){e.behavior=mode;e.think=0;e.path.clear();e.waypoint=0;e.windup=0;}
    if(mode==EnemyBehavior::Attack){e.path.clear();return;}
    e.windup=0;e.cooldown=std::max(e.cooldown,.5f);
    if(e.think==0){
        Vec3f destination=mode==EnemyBehavior::Patrol?initialSpawns[e.patrol%initialSpawns.size()]:e.lastSeen;
        if(mode==EnemyBehavior::Patrol&&length(destination-e.feet)<1){++e.patrol;destination=initialSpawns[e.patrol%initialSpawns.size()];}
        e.path=planner(e.feet,destination);e.waypoint=0;e.think=1.2f+float(index)*.13f;
    }
    while(e.waypoint<e.path.size()&&length(e.path[e.waypoint]-e.feet)<.08f)++e.waypoint;
    if(e.waypoint>=e.path.size())return;
    auto delta=e.path[e.waypoint]-e.feet;float distance=length(delta);if(distance<1e-5f)return;
    float desired=std::atan2(delta.x,delta.z),turn=std::remainder(desired-e.yaw,6.283185307f);
    e.yaw+=std::clamp(turn,-3.f*dt,3.f*dt);if(std::abs(turn)>.35f)return;
    Vec3f candidate;if(!motion(e.feet,e.feet+delta*(std::min(distance,1.5f*dt)/distance),candidate)){e.path.clear();e.think=.3f;return;}
    if(length(candidate-playerFeet)<1.2f)return;
    for(size_t i=0;i<actors.size();i++)if(i!=index&&actors[i].health>0&&length(candidate-actors[i].feet)<.7f)return;
    float travelled=length(candidate-e.feet);if(travelled>1.5f*dt+.03f)return;
    recordMovement(e,candidate,dt);
}
EncounterFrame Encounter::advance(float elapsed,Vec3f playerFeet,float playerHeight,const Visibility& clear){
    EncounterFrame result;if(!std::isfinite(elapsed)||elapsed<=0||!std::isfinite(playerFeet.x)||!std::isfinite(playerFeet.y)||!std::isfinite(playerFeet.z)||!std::isfinite(playerHeight))return result;elapsed=std::min(elapsed,.05f);
    hurt=std::max(0.f,hurt-elapsed);playerHeight=std::clamp(playerHeight,.7f,2.f);
    for(auto& e:actors){e.age+=elapsed;if(e.health<=0)e.deadTime+=elapsed;e.speed=0;}
    if(state==EncounterPhase::Countdown){stateTime=std::max(0.f,stateTime-elapsed);if(stateTime==0)state=EncounterPhase::Fighting;return result;}
    if(state==EncounterPhase::Dead||state==EncounterPhase::Won){stateTime+=elapsed;return result;}
    if(state==EncounterPhase::Intermission){
        stateTime=std::max(0.f,stateTime-elapsed);if(stateTime>0)return result;
        auto sites=spawns?spawns(playerFeet,unsigned(actors.size()),currentWave+1):initialSpawns;
        bool valid=sites.size()==actors.size();for(size_t i=0;i<sites.size();i++){
            auto p=sites[i];if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||length(p-playerFeet)<12)valid=false;
            for(size_t j=0;j<i;j++)if(length(p-sites[j])<2)valid=false;
        }
        if(!valid){stateTime=2;return result;}
        spawn(sites);++currentWave;playerHealth=maxHealth;hurt=0;state=EncounterPhase::Fighting;result.waveStarted=true;return result;
    }
    if(state!=EncounterPhase::Fighting)return result;
    for(size_t i=0;i<actors.size();i++){
        auto& e=actors[i];if(e.health<=0)continue;
        Vec3f torso=playerFeet+Vec3f{0,playerHeight*.65f,0};
        bool visible=length(torso-e.feet)<65&&clear(e.feet+Vec3f{0,1.4f,0},torso);
        moveEnemy(i,elapsed,playerFeet,visible);
        updateWalkBlend(e,elapsed);
        if(planner&&e.behavior!=EnemyBehavior::Attack)continue;
        auto delta=playerFeet-e.feet;float desired=std::atan2(delta.x,delta.z),turn=std::remainder(desired-e.yaw,6.283185307f);
        e.yaw+=std::clamp(turn,-3.f*elapsed,3.f*elapsed);if(std::abs(turn)>.15f){e.windup=0;continue;}
        Vec3f muzzle=e.feet+Vec3f{std::sin(e.yaw)*.6f,1.4f,std::cos(e.yaw)*.6f};
        Vec3f target=playerFeet+Vec3f{0,playerHeight*.65f,0};
        if(length(target-muzzle)>85||!clear(e.feet+Vec3f{0,1.4f,0},muzzle)||!clear(muzzle,target)){e.windup=0;e.cooldown=std::max(e.cooldown,.3f);continue;}
        if(e.windup>0){
            e.windup=std::max(0.f,e.windup-elapsed);
            if(e.windup==0){
                auto aim=e.aim;const auto direction=normalize(aim-muzzle);auto end=aim+direction*.6f;
                float t=capsuleFraction(muzzle,end,playerFeet,.25f,playerHeight);
                bool hit=t<=1&&clear(muzzle,muzzle+(end-muzzle)*t);
                result.shots.push_back({muzzle,end,hit,e.team,e.kit});++e.shots;
                // Slow, telegraphed practice fire. Every third shot is aimed at
                // the last visible torso position; others miss laterally.
                e.cooldown=2.5f+float(i)*.2f;
                if(hit){playerHealth=std::max(0.f,playerHealth-shotDamage);hurt=.35f;++received;
                    if(playerHealth==0){state=EncounterPhase::Dead;stateTime=0;result.died=true;break;}}
            }
        }else{
            e.cooldown=std::max(0.f,e.cooldown-elapsed);
            if(e.cooldown==0){e.windup=.5f;e.aim=target;
                if(e.shots%3!=2){Vec3f side{std::cos(e.yaw),0,-std::sin(e.yaw)};e.aim=e.aim+side*(e.shots%2?-.8f:.8f);}}
        }
    }
    return result;
}

void Encounter::BotCombat::reset(){
    target=-2;selected=0;trigger=false;
    for(auto& gun:weapons){gun.reset();gun.autoReloadEnabled=true;}
}
void Encounter::startConquest(const std::vector<Enemy>& roster,const BotKitWeapons& weapons){
    reset();conquest=true;actors=roster;roundScores.start(actors,2);++spawnGeneration;
    shotRandom.seed(1);
    combatants.resize(actors.size());
    for(size_t i=0;i<actors.size();++i){
        for(int slot=0;slot<2;++slot)
            combatants[i].weapons[slot].definition=weapons.at(actors[i].team).at(actors[i].kit)[slot];
        combatants[i].reset();
    }
    state=EncounterPhase::Fighting;
}
void Encounter::deployConquestPlayer(){
    playerHealth=maxHealth;hurt=0;stateTime=0;state=EncounterPhase::Fighting;
}
bool Encounter::respawnActor(size_t i,Vec3f feet){
    auto& old=actors.at(i);if(old.health>0)return false;
    Enemy next;next.feet=feet;next.team=old.team;next.kit=old.kit;next.lifeId=old.lifeId+1;
    next.think=float(i%5)*.13f;next.cooldown=1.f;old=next;combatants.at(i).reset();return true;
}
static void updatePosture(Enemy& actor,BotSoldierPose next,const SoldierHitProfile* profile,float dt,bool stationary){
    const auto previous=actor.pose;
    actor.pose=next;
    auto& change=actor.postureChange;
    if(!profile || !profile->proneFrames){change={};return;}
    const bool directional=profile->proneClips[1].frames>0;
    if(!directional && (!stationary || previous==BotSoldierPose::Crouching || next==BotSoldierPose::Crouching)){
        change={};return;
    }
    const bool down=next==BotSoldierPose::Lying;
    if(previous!=next){
        if(!down && previous!=BotSoldierPose::Lying){change={};return;}
        change.blendStance=unsigned(previous);
        if(directional && down){
            const float speed=length(actor.horizontalVelocity);
            const auto dir=speed>0.f?actor.horizontalVelocity*(1.f/speed):Vec3f{};
            const float cosine=std::cos(actor.yaw),sine=std::sin(actor.yaw);
            // The 3P system receives planar speed before the 1P stance scaling.
            change.direction=soldierProneDirection(speed,cosine*dir.x-sine*dir.z,sine*dir.x+cosine*dir.z);
        }else change.direction=ProneDirection::Still;
        change.fadeFromProne=!down && (directional || !change.active);
        if(directional || !change.active)change.frame=down?0.f:float(profile->proneFrames-1);
        change.active=true;change.elapsed=0;
    }else if(change.active){
        change.frame+=(down?1.f:-1.f)*dt*profile->proneFps;
        change.elapsed+=dt;
    }
    if(!change.active)return;
    const auto& clip=profile->proneClips[unsigned(change.direction)];
    if(change.frame>=float(clip.frames) || change.frame<=-1.f){change={};return;}
    const float fade=change.fadeFromProne || change.direction!=ProneDirection::Still?clip.fade:0.f;
    change.weight=fade>0?std::min(change.elapsed/fade,1.f):1.f;
}
void Encounter::fireBot(size_t index,float dt,Vec3f player,float height,bool present,const Visibility& clear,EncounterFrame& frame,bool wasStationary){
    auto& actor=actors[index];
    auto& combat=combatants[index];
    auto eyeHeight=[&](const Enemy& e){
        const auto* profile=hitProfiles[e.team][e.kit];
        return profile?1.4f+profile->cameraY[static_cast<unsigned>(e.pose)]-profile->cameraY[0]:1.4f;
    };
    auto eye=actor.feet+Vec3f{0,eyeHeight(actor),0};
    auto position=[&](int target){
        if(target<0)return player+Vec3f{0,height*.65f,0};
        const auto& other=actors[target];
        return other.feet+Vec3f{0,eyeHeight(other)*(1.1f/1.4f),0};
    };
    if(actor.cooldown<=0){
        combat.target=-2;
        int selected=combat.selected;
        float closest=std::numeric_limits<float>::max();
        auto consider=[&](int target){
            const auto point=position(target);
            const float distance=length(point-eye);
            if(distance>=closest)return;
            for(int slot=0;slot<2;++slot){
                const auto& gun=combat.weapons[slot];
                if(distance<gun.definition.aiMinRange || distance>gun.definition.aiMaxRange ||
                   (gun.ammo==0 && gun.spareMagazines==0))continue;
                if(clear(eye,point)){closest=distance;combat.target=target;selected=slot;}
                break;
            }
        };
        if(actor.team==1 && present && alive())consider(-1);
        for(size_t i=0;i<actors.size();++i)
            if(actors[i].team!=actor.team && actors[i].health>0)consider(int(i));
        if(selected!=combat.selected){
            combat.weapons[combat.selected].holster();combat.selected=selected;combat.trigger=false;
            combat.weapons[selected].releaseTrigger();
            frame.weaponCues.push_back({BotWeaponSound::Deploy,actor.team,actor.kit,selected,eye,unsigned(index+1)});
        }
        actor.cooldown=.45f+float(index%4)*.08f;
    }
    auto& gun=combat.weapons[combat.selected];
    bool targetAlive=combat.target==-1?(present && alive()):combat.target>=0 && actors[combat.target].health>0;
    const auto* profile=hitProfiles[actor.team][actor.kit];
    auto desired=targetAlive && profile && profile->visuallyPosed?gun.definition.aiFiringPose:BotSoldierPose::Standing;
    updatePosture(actor,desired,profile,dt,wasStationary);
    eye=actor.feet+Vec3f{0,eyeHeight(actor),0};
    const auto mode=gun.definition.fireModes[gun.fireMode];
    combat.trigger=targetAlive && (mode==2 || (!combat.trigger && gun.cooldown<=dt));
    const auto action=gun.advance(dt,combat.trigger,false);
    if(action.reloadStarted)frame.weaponCues.push_back({BotWeaponSound::Reload,actor.team,actor.kit,combat.selected,eye,unsigned(index+1)});
    if(!action.shot)return;
    // A burst may finish after its target disappears. Retain the last aim for those rounds.
    if(targetAlive)actor.aim=position(combat.target);
    auto direction=normalize(actor.aim-eye);
    if(length(direction)<.5f)return;
    actor.yaw=std::atan2(direction.x,direction.z);++actor.shots;
    const auto& def=gun.definition;
    auto aim=shotDirection(direction,def.baseDeviation,shotRandom);
    for(int pellet=0;pellet<def.pellets;++pellet){
        auto ray=shotDirection(aim,def.pelletDeviation,shotRandom);
        fired.push_back({eye,eye,ray*def.velocity,def.lifetime,index,actor.team,combat.selected,def.tracer.visible(gun.shots)});
    }
    frame.shots.push_back({eye,eye+aim*length(actor.aim-eye),false,actor.team,actor.kit,combat.selected});
}

void Encounter::advanceBotProjectiles(float dt,Vec3f player,float height,bool present,
        const ObstructionTrace& wall,EncounterFrame& frame,const PlayerHitPose& localPose){
    for(auto& shot:fired){
        float step=std::min(dt,shot.remaining);
        auto end=shot.position+shot.velocity*step;
        auto obstruction=wall(shot.position,end);
        float nearest=obstruction.fraction;
        int victim=-2;
        int bodyMaterial=-1;
        auto consider=[&](int id,MaterialContact contact){
            if(contact.fraction<=1 && contact.fraction<nearest){
                nearest=contact.fraction;victim=id;bodyMaterial=contact.material;
            }
        };
        if(present && alive()){
            if(auto* profile=hitProfiles[2].at(localPose.kit)){
                float stance=profile->trackedStance(height-standingTrackingHeight);
                consider(-1,profile->trace(shot.position,end,player,localPose.yaw,localPose.age,
                    localPose.walkDistance,localPose.walkSpeed,stance));
            }else consider(-1,{capsuleFraction(shot.position,end,player,.25f,height),-1});
        }
        for(size_t i=0;i<actors.size();++i)
            if(i!=shot.shooter && actors[i].health>0)consider(int(i),traceActor(i,shot.position,end));
        if(victim!=-2){
            auto impact=shot.position+(end-shot.position)*nearest;
            const auto& def=combatants[shot.shooter].weapons[shot.slot].definition;
            if(bodyMaterial>=0)frame.impacts.push_back({impact,def.projectileMaterial,bodyMaterial,true});
            float damage=def.falloff.at(def.damage,length(impact-shot.origin));
            if(damageMaterials)damage*=damageMaterials->multiplier(def.projectileMaterial,bodyMaterial);
            if(victim==-1 && shot.team!=2){
                frame.died|=hurtPlayer(damage,shot.shooter+1,player);
                frame.playerHit=true;
            }else if(victim>=0 && actors[victim].team!=shot.team){
                hurtBot(size_t(victim),damage,shot.shooter+1);
            }
        }
        if(victim==-2 && nearest<=1 && obstruction.material>=0){
            auto point=shot.position+(end-shot.position)*nearest;
            const auto& def=combatants[shot.shooter].weapons[shot.slot].definition;
            frame.impacts.push_back({point,def.projectileMaterial,obstruction.material});
        }
        if(shot.tracer){
            auto stop=shot.position+(end-shot.position)*std::min(nearest,1.f);
            frame.tracers.push_back({shot.position,stop,shot.team,actors[shot.shooter].kit,shot.slot});
        }
        shot.remaining=nearest<=1?0:shot.remaining-step;shot.position=end;
    }
    std::erase_if(fired,[](const auto& shot){return shot.remaining<=0;});
}

static bool reachedWaypoint(const Enemy& actor,const BotGroundMotion* ground,float poseSpeed){
    const auto delta=actor.path[actor.waypoint]-actor.feet;
    if(!ground)return length(delta)<.001f;
    // Nav portals describe passages. Ground height comes from map collisions beneath the body.
    // The portal can fall behind a curb or over a sloping face. Advance when the
    // soldier footprint reaches the portal within the next native physics step.
    const float reach=ground->radius+poseSpeed/30.f;
    return std::hypot(delta.x,delta.z)<=reach && std::abs(delta.y)<=ground->height;
}
static void followWaypoint(Enemy& actor,float speed,float dt,const BotGroundMotion* ground){
    const auto delta=actor.path[actor.waypoint]-actor.feet;
    if(ground)actor.requestedMoveSpeed=speed;
    else {
        const float distance=length(delta);
        recordMovement(actor,actor.feet+delta*(std::min(distance,speed*dt)/distance),dt);
    }
    if(delta.x!=0 || delta.z!=0)actor.yaw=std::atan2(delta.x,delta.z);
}
EncounterFrame Encounter::advanceConquest(float dt,Vec3f player,float height,bool present,const Visibility& clear,
        const std::function<std::vector<obf2::Vec3f>(obf2::Vec3f,int)>& plan,float runSpeed,const std::function<std::pair<int,Vec3f>(const Enemy&)>& chooseGoal,
        const ObstructionTrace& wall,const PlayerHitPose& localPose,const BotGroundMotion* ground){
    EncounterFrame frame;
    hurt=std::max(0.f,hurt-dt);
    for(size_t i=0;i<actors.size();i++){
        auto& actor=actors[i];actor.age+=dt;
        if(actor.health>0 && actor.assisting)continue;
        const bool wasStationary=actor.speed<.001f && actor.waypoint>=actor.path.size();
        actor.speed=0;
        if(actor.health<=0){actor.deadTime+=dt;continue;}
        actor.think=std::max(0.f,actor.think-dt);actor.cooldown=std::max(0.f,actor.cooldown-dt);
        fireBot(i,dt,player,height,present,clear,frame,wasStationary);
        actor.horizontalVelocity={};
        if(actor.think==0){
            auto [id,goal]=chooseGoal(actor);
            bool arrived=length(Vec3f{actor.feet.x-goal.x,0,actor.feet.z-goal.z})<2.f;
            if(arrived){actor.path.clear();actor.waypoint=0;}
            else if(id!=actor.goal || actor.waypoint>=actor.path.size()){actor.path=plan(actor.feet,id);actor.waypoint=0;}
            actor.goal=id;actor.think=1.5f+float(i%7)*.15f;
        }
        const float poseSpeed=runSpeed*poseSpeedScale[static_cast<unsigned>(actor.pose)];
        while(actor.waypoint<actor.path.size() && reachedWaypoint(actor,ground,poseSpeed))++actor.waypoint;
        if(actor.waypoint>=actor.path.size())continue;
        followWaypoint(actor,poseSpeed,dt,ground);
    }
    for(size_t i=0;i<actors.size();++i){
        auto& actor=actors[i];
        if(actor.health<=0)continue;
        if(ground)ground->advance(i,actor,dt);
        actor.requestedMoveSpeed=0;
        const auto* profile=hitProfiles[actor.team][actor.kit];
        updateWalkBlend(actor,dt,profile?profile->sampleSpeeds[static_cast<unsigned>(actor.pose)]:1.5f);
    }
    advanceBotProjectiles(dt,player,height,present,wall,frame,localPose);
    return frame;
}

void Encounter::accountDeath(size_t index){
    Enemy& actor=actors.at(index);
    if(actor.health>0 || actor.deathCharged)return;
    actor.deathCharged=true;
    roundScores.death(index+1);
}

std::vector<Encounter::DownEvent> Encounter::takeDownEvents(){
    std::vector<DownEvent> events;
    events.swap(downs);
    return events;
}

bool Encounter::hurtBot(size_t index,float amount,size_t attacker){
    if(!conquest || index>=actors.size() || attacker>actors.size() || !(amount>0) || !std::isfinite(amount))return false;
    Enemy& actor=actors[index];
    if(actor.health<=0)return false;
    actor.health=std::max(0.f,actor.health-amount);
    if(actor.health==0){
        actor.rescueTarget=-1;actor.assisting=false;actor.paddleWindup=0;
        actor.deadTime=actor.speed=actor.windup=0;
        actor.path.clear();
        if(attacker==0 && actor.team!=2){++killed;++totalKilled;}
        roundScores.down(attacker,index+1);
        downs.push_back({attacker,index+1,actor.feet});
        voices.push_back({SoldierVoice::Death,actor.team,actor.kit,actor.feet,false});
    }
    return true;
}
bool Encounter::replenishBot(size_t index,ItemKind kind,float strength){
    if(!conquest || index>=actors.size() || actors[index].health<=0 || !std::isfinite(strength) || strength<=0)return false;
    if(kind==ItemKind::Medkit){
        auto& health=actors[index].health;
        if(health>=maxHealth)return false;
        health=std::min(maxHealth,health+strength);
        return true;
    }
    if(kind!=ItemKind::Ammokit)return false;
    bool supplied=false;
    for(auto& gun:combatants[index].weapons)
        if(gun.replenishReserves(strength))supplied=true;
    return supplied;
}
bool Encounter::reviveBot(size_t index,size_t medic,float restored){
    if(!conquest || index>=actors.size() || medic>actors.size() || medic==index+1 || !(restored>0) || !std::isfinite(restored))return false;
    Enemy& actor=actors[index];
    if(actor.health>0 || actor.deathCharged || actor.team!=(medic?actors[medic-1].team:2))return false;
    actor.health=std::min(maxHealth,restored);
    actor.deadTime=0;actor.think=0;actor.waypoint=0;actor.goal=0;actor.path.clear();
    roundScores.revive(medic,index+1);
    voices.push_back({SoldierVoice::Revive,actor.team,actor.kit,actor.feet,false});
    return true;
}
bool Encounter::revivePlayer(size_t medic,float restored){
    if(!conquest || state!=EncounterPhase::Dead || !medic || medic>actors.size() ||
       actors[medic-1].team!=2 || !(restored>0) || !std::isfinite(restored))return false;
    state=EncounterPhase::Fighting;
    playerHealth=std::min(maxHealth,restored);hurt=0;
    roundScores.revive(medic,0);
    voices.push_back({SoldierVoice::Revive,2,-1,lastPlayerDown,true});
    return true;
}

namespace {
// Match the orientation used to display critically wounded soldiers.
obf2::Vec3f fallenAxis(const Enemy& e,float& offset){
    float t=std::clamp(e.deadTime/.65f,0.f,1.f);
    t=t*t*(3-2*t);offset=.18f*t;
    float angle=t*1.57079632679f;
    return {-std::sin(e.yaw)*std::sin(angle),std::cos(angle),-std::cos(e.yaw)*std::sin(angle)};
}

float casualtyFraction(Vec3f from,Vec3f to,const Enemy& e){
    float lift;
    Vec3f up=fallenAxis(e,lift),side{std::cos(e.yaw),0,-std::sin(e.yaw)};
    Vec3f normal=cross(side,up);
    auto local=[&](Vec3f p){
        Vec3f d=p-e.feet-Vec3f{0,lift,0};
        return Vec3f{dot(d,side),dot(d,up),dot(d,normal)};
    };
    return capsuleFraction(local(from),local(to),{},.30f,1.7f);
}
}

EnemyHit Encounter::tracePaddles(Vec3f from,Vec3f to,float wallFraction)const{
    EnemyHit hit;hit.point=to;
    if(!conquest || !alive())return hit;
    float closest=std::min(wallFraction,1.00001f);
    for(size_t i=0;i<actors.size();++i){
        const auto& actor=actors[i];
        MaterialContact contact;
        if(actor.health>0)contact=traceActor(i,from,to);
        else if(actor.team==2 && !actor.deathCharged)contact.fraction=casualtyFraction(from,to,actor);
        const float t=contact.fraction;
        if(t<closest && t<=1){closest=t;hit={int(i),t,from+(to-from)*t,contact.material};}
    }
    return hit;
}

bool Encounter::advanceMedics(float dt,Vec3f localBody,float localTimeLeft,float manDownTime,
        const WeaponDefinition& paddles,float restoreRate,float runSpeed,const Visibility& clear,
        const std::function<std::vector<Vec3f>(Vec3f,Vec3f,float)>& route,const BotGroundMotion* ground){
    if(!conquest || dt<=0 || !std::isfinite(dt))return false;
    bool playerRevived=false;
    auto timeLeft=[&](int patient,int team){
        if(patient==0)return team==2 && !alive()?localTimeLeft:0.f;
        const Enemy& e=actors.at(size_t(patient-1));
        return e.team==team && e.health<=0 && !e.deathCharged?std::max(0.f,manDownTime-e.deadTime):0.f;
    };
    auto position=[&](int patient){return patient==0?localBody:actors[size_t(patient-1)].feet;};
    for(size_t i=0;i<actors.size();++i){
        Enemy& medic=actors[i];
        if(medic.kit!=5 || medic.health<=0)continue;
        medic.paddleCharge=std::min(1.f,medic.paddleCharge+restoreRate*dt);
        medic.rescueThink=std::max(0.f,medic.rescueThink-dt);
        auto release=[&](){
            if(medic.assisting){medic.path.clear();medic.waypoint=0;medic.goal=0;medic.think=0;}
            medic.assisting=false;medic.rescueTarget=-1;medic.paddleWindup=0;
        };
        if(medic.rescueTarget>=0 && timeLeft(medic.rescueTarget,medic.team)<=dt)release();
        if(medic.paddleCharge<paddles.abilityCost || (medic.rescueTarget<0 && medic.rescueThink>0))continue;
        auto inReach=[&](Vec3f body){
            auto eye=medic.feet+Vec3f{0,1.25f,0}, target=body+Vec3f{0,.28f,0};
            return length(eye-target)<=paddles.reviveAiRange && clear(eye,target);
        };
        if(medic.rescueTarget<0){
            medic.rescueThink=.5f;
            std::vector<std::pair<float,int>> candidates;
            for(int patient=0;patient<=int(actors.size());++patient){
                float time=timeLeft(patient,medic.team)-paddles.launchDelay-dt;
                if(time<=0 || patient==int(i+1))continue;
                float distance=length(position(patient)-medic.feet);
                if(distance>runSpeed*time+paddles.reviveAiRange)continue;
                bool claimed=std::any_of(actors.begin(),actors.end(),[&](const Enemy& ally){
                    return ally.team==medic.team && ally.health>0 && ally.assisting && ally.rescueTarget==patient;
                });
                if(!claimed)candidates.emplace_back(distance,patient);
            }
            std::sort(candidates.begin(),candidates.end());
            for(auto [distance,patient]:candidates){
                auto at=position(patient);
                std::vector<Vec3f> path;
                if(!inReach(at)){
                    path=route(medic.feet,at,(timeLeft(patient,medic.team)-paddles.launchDelay-dt)*runSpeed);
                    if(path.empty())continue;
                }
                medic.rescueTarget=patient;medic.assisting=true;medic.waypoint=0;medic.path=std::move(path);
                break;
            }
        }
        if(!medic.assisting)continue;
        medic.pose=BotSoldierPose::Standing;
        medic.postureChange={};
        medic.speed=0;medic.horizontalVelocity={};
        auto body=position(medic.rescueTarget);
        if(inReach(body)){
            medic.yaw=std::atan2(body.x-medic.feet.x,body.z-medic.feet.z);
            medic.paddleWindup+=dt;
            if(medic.paddleWindup+1e-6f>=paddles.launchDelay && timeLeft(medic.rescueTarget,medic.team)>dt){
                bool success=medic.rescueTarget==0?revivePlayer(i+1,paddles.reviveHealth):
                    reviveBot(size_t(medic.rescueTarget-1),i+1,paddles.reviveHealth);
                if(success){
                    medic.paddleCharge=std::max(0.f,medic.paddleCharge-paddles.abilityCost);
                    playerRevived|=medic.rescueTarget==0;
                }
                release();
            }
            continue;
        }
        medic.paddleWindup=0;
        while(medic.waypoint<medic.path.size() && reachedWaypoint(medic,ground,runSpeed))++medic.waypoint;
        if(medic.waypoint==medic.path.size()){release();continue;}
        followWaypoint(medic,runSpeed,dt,ground);
    }
    return playerRevived;
}

bool Encounter::hurtPlayer(float amount,size_t attacker,Vec3f feet){
    if(!conquest || !alive() || !(amount>0) || !std::isfinite(amount) || attacker>actors.size())return false;
    playerHealth=std::max(0.f,playerHealth-amount);hurt=.35f;++received;
    if(playerHealth>0){
        voices.push_back({SoldierVoice::Injury,2,-1,feet,true});
        return false;
    }
    lastPlayerDown=feet;
    voices.push_back({SoldierVoice::Death,2,-1,feet,true});
    state=EncounterPhase::Dead;
    roundScores.down(attacker,0);downs.push_back({attacker,0,feet});
    return true;
}
bool Encounter::voluntaryDeath(Vec3f feet){
    if(!conquest || !alive())return false;
    state=EncounterPhase::Dead;playerHealth=0;hurt=0;
    roundScores.down(0,0);roundScores.death(0);
    lastPlayerDown=feet;
    voices.push_back({SoldierVoice::Death,2,-1,feet,true});
    return true;
}
