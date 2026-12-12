#include "bf2_world.h"
#include "installed_maps.h"
#include "placed_ambient.h"
#include "vehicle_surface_ray.h"
#include "bot_grounding.h"
#include "player_footsteps.h"
#include "control_flag_model.h"
#include "vehicle_heightmap.h"
#include "vehicle_pad.h"
#include "car_spec.h"
#include "boat_spec.h"
#include "car_ground_sound.h"
#include "vehicle_wheel_probe.h"
#include "spring_terrain.h"
#include "vehicle_hull_terrain.h"
#include "spring_contact_projection.h"
#include "car_ground_materials.h"
#include "ground_driver_pose.h"
#include "ground_steering_wheel.h"
#include "jet_drives.h"
#include "jet_chassis.h"
#include "jet_wings.h"
#include "aircraft_tree.h"
#include "aircraft_spawn.h"
#include "vehicle_countermeasures.h"
#include "vehicle_buttons.h"
#include "pilot_mouse.h"
#include "projectile_world.h"
#include "quest_log.h"
#include "navigation.h"
#include "infantry_nav.h"
#include <algorithm>
#include <chrono>
#include <limits>
#include <cerrno>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
#include <set>
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/level/level.h"
#include "obf2/server/collision_objects.h"
#include "obf2/server/soldier_move.h"
#include "obf2/server/soldier_node.h"
#include "obf2/server/soldier_sprint.h"
#include "obf2/session/remote_world.h"
#include "miniz.h"

#ifdef BF2_ROUND_CHECK_STDOUT
#define WORLD_LOG(...) do { std::printf(__VA_ARGS__); std::putchar('\n'); } while(false)
#else
#define WORLD_LOG(...) __android_log_print(ANDROID_LOG_INFO, "BF2Quest", __VA_ARGS__)
#endif

struct Bf2World::State {
    obf2::FileSystem files;
    obf2::game::Registry registry;
    obf2::level::Level level;
    std::array<unsigned,3> flagModels{11,10,12};
    obf2::level::GameplayObjects gameplay;
    std::unique_ptr<obf2::server::CollisionLibrary> library;
    std::unique_ptr<obf2::server::CollisionWorld> collision;
    obf2::server::PhysicsConstants physics, basePhysics;
    std::array<std::array<obf2::server::PhysicsConstants,7>,3> botPhysics;
    std::vector<BotGroundBody> botBodies;
    obf2::server::SprintState sprint, sprintDefaults;
    obf2::server::BodyState body;
    obf2::server::SwimState swim;
    obf2::server::TickAccumulator clock;
    obf2::Vec3f origin, previous;
    PlayerHitPose localPose;
    bool jumpPending = false, sprintLastTick = false;
    unsigned long long ticks = 0;
    Equipment equipment;
    std::string localSoldierName;
    const SoldierHitProfile* localSoldierProfile=nullptr;
    WeaponState& weapon(){return equipment.weapon();}
    const WeaponState& weapon()const{return equipment.weapon();}
    void applySoldier(int team,unsigned slot){
        const auto& name=level.kitSoldiers[team][slot];
        localSoldierName=obf2::normalizeAssetPath(name);
        localSoldierProfile=&soldierProfiles.at(localSoldierName);
        const auto* soldier=registry.find(name);
        if(!soldier)throw std::runtime_error("Missing kit soldier template: "+name);
        sprintDefaults={};
        physics=basePhysics;
        auto take=[&](const char* key,float& value){if(auto setting=soldier->number(key))value=*setting;};
        take("SprintDissipationTime",sprintDefaults.dissipationTime);
        take("SprintRecoverTime",sprintDefaults.recoverTime);
        take("SprintLimit",sprintDefaults.limit);
        take("SprintLossAtJump",sprintDefaults.lossAtJump);
        take("mass",physics.mass);
        take("drag",physics.drag);
    }
    ProjectileWorld projectiles;
    ProjectileWorld assetProjectiles;
    ProjectileWorld driveSurfaces;
    GroundMaterials driveMaterials;
    TerrainMaterials driveTerrain;
    struct GroundCar { CarChassisSpec spec; CarChassis chassis; ProjectileWorld localProjectiles; std::vector<VehicleImpactContact> bodyContacts; GroundSteeringWheelMotion wheel;
        CarGroundSoundControl groundSound;
        const CarGroundRecording* selectedGround=nullptr;
    };
    struct MovingBoat { BoatSpec spec; BoatChassis chassis; ProjectileWorld localProjectiles; std::vector<VehicleImpactContact> bodyContacts; };
    std::map<size_t,MovingBoat> boats;
    std::map<size_t,GroundCar> cars;
    std::map<std::string,std::optional<CarEngineRecordings>,std::less<>> carRecordings;
    double groundSeconds=0;
    std::uint64_t groundTicks=0;
    VehicleCountermeasures countermeasures;
    std::vector<std::optional<uint32_t>> assetColliders;
    ProjectileHit trace(obf2::Vec3f from,obf2::Vec3f to)const{
        auto fixed=projectiles.trace(from,to);
        auto movable=assetProjectiles.trace(from,to);
        auto nearest=movable.hit && (!fixed.hit || movable.fraction<fixed.fraction)?movable:fixed;
        auto traceHull=[&](const AircraftBody& hull,const ProjectileWorld& geometry){
            auto local=[&](obf2::Vec3f p){
                p=p-hull.position;
                auto component=[&](int axis){const auto* v=hull.orientation.m+axis*4;return p.x*v[0]+p.y*v[1]+p.z*v[2];};
                return obf2::Vec3f{component(0),component(1),component(2)};
            };
            auto hit=geometry.trace(local(from),local(to));
            if(hit.hit && (!nearest.hit || hit.fraction<nearest.fraction)){
                hit.point=from+(to-from)*hit.fraction;
                hit.normal=normalize(obf2::transformDirection(hull.orientation,hit.normal));
                nearest=hit;
            }
        };
        for(const auto& [_,boat]:boats)traceHull(boat.chassis.body,boat.localProjectiles);
        for(const auto& [_,car]:cars)traceHull(car.chassis.body,car.localProjectiles);
        for(const auto& [_,jet]:jetBodies)traceHull(jet.chassis.rigid.body,jet.localProjectiles);
        return nearest;
    }
    struct Bullet {obf2::Vec3f position,velocity;float life,damage;float restoreHealth=0;DamageFalloff falloff{};float distance=0;const TracerDefinition* tracer=nullptr;int material=-1;};
    std::minstd_rand shotRandom;
    std::optional<float> pendingPaddles;
    obf2::Vec3f fallenPlayer{};
    std::vector<Bullet> bullets;
    std::vector<ShotVisual> visuals;
    std::vector<ActiveMuzzleLight> lights;
    int playerTeam=2;
    refractor::BotTuning botTuning;
    refractor::ExplosiveWorld explosives;
    std::vector<refractor::ExplosionEvent> recentExplosions;
    std::map<size_t,refractor::VehicleCombatState> vehicleCombat;
    refractor::ParachuteState parachute;
    bool autoParachute=true;
    Encounter::BotKitWeapons kitWeapons;
    SoldierHitProfiles soldierProfiles;
    SoldierDamageMaterials soldierMaterials;
    PlayerFootsteps footsteps;
    std::vector<PlayerFootstepCue> pendingFootsteps;
    std::vector<BotFootstepCue> pendingBotFootsteps;
    std::vector<PlayerFootsteps::Clock> botClocks;
    std::map<std::string,SoldierVoiceBank> impactSounds;
    std::map<std::string,CarGroundRecording> groundRecordings;
    std::map<std::pair<int,int>,const CarGroundRecording*> groundSounds;
    SoldierVoiceBank injuryVoice;
    MapAmbience ambient;
    std::optional<VehicleSoundTweaks> soundTweaks;
    VehicleCabinBank cabin;
    HelicopterSoundBank helicopterAudio;
    FixedWingSoundBank fixedWingAudio;
    VehicleHornBank horns;
    SoldierLighting soldierLighting;
    SoundPropagation soundSettings;
    std::map<std::string,std::array<SoldierVoiceBank,2>> soldierVoices;
    std::map<std::string,BotWeaponSounds> botSounds;
    void flash(WorldPoint p,const MuzzleLightDefinition& def){
        if(def.outer>0&&def.intensity>0)lights.push_back({{p.x,p.y,p.z},def,.05f});
    }
    unsigned hits=0;
    Encounter encounter;
    Navigation navigation;
    bool practicePrepared=false;
    InfantryNav roundNav;
    ConquestRound round;
    std::vector<RoundAsset> assets;
    int seatNumber=0;
    std::map<std::pair<size_t,int>,int> vehicleGroups;
    std::optional<size_t> occupiedVehicle;
    std::vector<size_t> emptySpawners;
    std::vector<VehiclePadTiming> padTiming;
    std::vector<float> padCountdown;
    unsigned assetRevision=0;
    std::vector<VehicleSpritePose> jetBoostSprites;
    std::uint64_t jetSpriteSerial=0;
    std::map<size_t,std::vector<JetDrive>> jetDrives;
    std::map<size_t,std::vector<JetWing>> jetWings;
    struct GroundedJet { JetGroundSpec spec; JetChassis chassis; ProjectileWorld localProjectiles; };
    std::map<size_t,GroundedJet> jetBodies;
    JetSurfacePoses jetSurfacePoses;
    RotorFrames rotorFrames;
    PilotMouse pilotMouse;
    PilotMouseMap pilotMouseMap,helicopterMouseMap,cameraMouseMap;
    std::map<std::pair<size_t,int>,AircraftOpticsMotion> optics;
    std::array<float,2> cameraMouseFraction{};
    std::array<int,2> cameraMouseCounts{};
    void clearCameraInput(){cameraMouseFraction={};cameraMouseCounts={};}
    double engineSeconds=0;
    float densityZeroHeight=1000.f;  // PC BasicPhysicsSystem constructor default.
    void placeSpawnedMobile(const obf2::game::ObjectTemplate& hull,std::vector<ProjectileWorld>& priorGeometry){
        if(!hull.number("hasCollisionPhysics").value_or(0) ||
           !hull.number("hasMobilePhysics").value_or(0) || !library->meshOf(hull))return;
        const auto bounds=assembledAircraftBounds(registry,*library,hull);
        if(!bounds)return;
        auto& spawned=assets.back();
        auto traceObject=[&](obf2::Vec3f from,obf2::Vec3f delta)->std::optional<obf2::Vec3f>{
            auto nearest=projectiles.trace(from,from+delta,false);
            // PC traverses the existing objects, including earlier spawns in this batch, and excludes the newly spawned hull.
            while(priorGeometry.size()+1<assets.size()){
                const auto& asset=assets[priorGeometry.size()];
                obf2::level::StaticObject entry;
                entry.templateName=asset.templateName;
                entry.position=asset.position;
                entry.transform=asset.transform();
                entry.hasTransform=true;
                priorGeometry.emplace_back().build(*library,registry,{entry});
            }
            for(const auto& geometry:priorGeometry){
                const auto hit=geometry.trace(from,from+delta);
                if(hit.hit && (!nearest.hit || hit.fraction<nearest.fraction))nearest=hit;
            }
            return nearest.hit?std::optional(nearest.point):std::nullopt;
        };
        const auto terrainHeight=[&](float x,float z){return vehicleGroundContact(level,{x,0,z}).height;};
        if(auto position=adjustedAircraftSpawn(spawned.transform(),bounds->low.y,bounds->high.y,traceObject,terrainHeight))
            spawned.position=*position;
    }
    bool movingMarkersDirty=false;
    void syncMovingMarkers() {
        if(!movingMarkersDirty)return;
        std::vector<obf2::level::StaticObject> placements;
        placements.reserve(assets.size());
        for(const auto& asset:assets){
            obf2::level::StaticObject placed;
            placed.templateName=asset.templateName;
            placed.position=asset.position;
            placements.push_back(std::move(placed));
        }
        hud.manager().updateMapAssets(registry,placements);
        movingMarkersDirty=false;
    }
    template<class Bodies>
    void syncMovingCollisions(const Bodies& bodies) {
        for(size_t i=0;i<assets.size();++i)
            if(bodies.contains(assets[i].spawner) && assetColliders.at(i))
                collision->placeMovable(*assetColliders[i],assets[i].transform());
        movingMarkersDirty=true;
    }
    ProjectileWorld localVehicleGeometry(const obf2::game::ObjectTemplate& model) {
        obf2::level::StaticObject local;
        local.templateName=model.name;
        local.hasTransform=true;
        local.transform=obf2::Mat4::identity();
        ProjectileWorld result;
        result.build(*library,registry,{local});
        return result;
    }
    void spawnAvailableAssets(float dt){
        const size_t previousCount=assets.size();
        std::vector<ProjectileWorld> priorGeometry;
        std::erase_if(emptySpawners,[&](size_t index){
            const auto& site=gameplay.spawners.at(index);
            const int owner=round.owner(site.controlPointId);
            auto choice=site.templateByTeam.find(owner);
            if(choice==site.templateByTeam.end() || choice->second.empty())return false;
            if(!advanceVacantVehiclePad(padCountdown.at(index),dt))return false;
            assets.push_back({index,site.controlPointId,site.teamOnVehicle?owner:0,
                              obf2::normalizeAssetPath(choice->second),site.position,site.rotation,
                              loadDriverRig(registry,choice->second)});
            if(const auto* craft=registry.find(choice->second)){
                placeSpawnedMobile(*craft,priorGeometry);
                if(auto spec=loadGroundCar(registry,*library,*craft)){
                    const auto key=obf2::normalizeAssetPath(craft->name);
                    if(!carRecordings.contains(key)) {
                        std::optional<CarEngineRecordings> recordings;
                        for(const auto& child:craft->children) {
                            const auto* part=registry.find(child.name);
                            if(!part || part->className!="Engine")continue;
                            recordings=CarEngineRecordings::load(files,registry,*part,*soundTweaks);
                            if(!recordings) continue;
                            const auto engineToHull=obf2::translation({child.position.x,child.position.y,child.position.z})*
                                obf2::rotationYawPitchRoll(child.rotation.x,child.rotation.y,child.rotation.z);
                            for(auto& layer:recordings->layers)layer.position=obf2::transformPoint(engineToHull,layer.position);
                            break;
                        }
                        carRecordings.emplace(key,std::move(recordings));
                    }
                    GroundCar car{std::move(*spec),{}};
                    car.chassis.body.position=assets.back().position;
                    car.chassis.body.orientation=obf2::rotationYawPitchRoll(site.rotation.x,site.rotation.y,site.rotation.z);
                    if(questmap::hasVerifiedTrackUvs(obf2::normalizeAssetPath(craft->name)))
                        car.chassis.updateTrackUvs(car.spec,assets.back().trackUvs.emplace());
                    car.localProjectiles=localVehicleGeometry(*craft);
                    cars.insert_or_assign(index,std::move(car));
                }
                if(auto spec=loadBoat(registry,*library,*craft)){
                    MovingBoat boat{std::move(*spec),{}};
                    boat.chassis.body.position=assets.back().position;
                    boat.chassis.body.orientation=obf2::rotationYawPitchRoll(site.rotation.x,site.rotation.y,site.rotation.z);
                    boat.localProjectiles=localVehicleGeometry(*craft);
                    boats.insert_or_assign(index,std::move(boat));
                }
                auto engines=loadJetDrives(registry,*craft);
                auto helicopter=loadHelicopterRig(registry,*craft);
                if(!engines.empty() || !helicopter.joints.empty()){
                    if(auto spec=loadJetGroundSpec(registry,*library,*craft)){
                        JetChassis chassis;
                        chassis.helicopter=std::move(helicopter);
                        if(!engines.empty())chassis.afterburner.load(*craft);
                        chassis.rigid.body.position=assets.back().position;
                        chassis.rigid.body.orientation=obf2::rotationYawPitchRoll(site.rotation.x,site.rotation.y,site.rotation.z);
                        jetBodies.emplace(index,GroundedJet{std::move(*spec),std::move(chassis),localVehicleGeometry(*craft)});
                    }
                    jetDrives.emplace(index,std::move(engines));
                    jetWings.emplace(index,loadJetWings(registry,*craft));
                }
            }
            ++assetRevision;
            return true;
        });
        if(assets.size()==previousCount)return;
        std::vector<obf2::level::StaticObject> placements;
        placements.reserve(assets.size());
        for(size_t i=0;i<assets.size();++i){
            const auto& a=assets[i];
            obf2::level::StaticObject placed;
            placed.templateName=a.templateName;
            placed.position=a.position;
            placed.transform=a.transform();
            placed.hasTransform=true;
            if(i>=previousCount){
                const auto& pieces=library->soldierPieces(a.templateName);
                assetColliders.push_back(pieces.empty()?std::nullopt:
                    std::optional<uint32_t>(collision->addMovable(pieces,placed.transform)));
            }
            placements.push_back(std::move(placed));
        }
        hud.manager().updateMapAssets(registry,placements);
        for(size_t i=placements.size();i-->0;)if(cars.contains(assets[i].spawner) || boats.contains(assets[i].spawner) || jetBodies.contains(assets[i].spawner))placements.erase(placements.begin()+i);
        assetProjectiles.build(*library,registry,placements);
    }
    std::optional<OriginalHud::Deployment> spawnRequest,lastChoice;
    struct BotSite {int point;obf2::Vec3f feet;};
    std::vector<BotSite> botSites;
    unsigned siteCursor=0;
    std::optional<obf2::Vec3f> nextBotSite(int team,const std::vector<Enemy>& occupants){
        for(size_t i=0;i<botSites.size();i++){
            auto& site=botSites[(siteCursor+i)%botSites.size()];
            if(round.owner(site.point)!=team)continue;
            bool occupied=false;
            for(const auto& a:occupants)if(a.health>0 && obf2::length(a.feet-site.feet)<1.f)occupied=true;
            if(occupied)continue;
            siteCursor=unsigned((siteCursor+i+1)%botSites.size());return site.feet;
        }
        return std::nullopt;
    }
    CaptureObjective objective;
    std::vector<SupplyBag> bags;
    float abilityCharge=1;
    std::optional<obf2::Vec3f> supplyHand;

    bool replenish(ItemKind kind,float strength){
        if(!encounter.alive())return false;
        if(kind==ItemKind::Medkit)return encounter.heal(strength);
        return equipment.replenishReserves(strength);
    }

    void throwBag(const WeaponDefinition& item,obf2::Vec3f hand,obf2::Vec3f muzzle,obf2::Vec3f direction){
        const auto obstruction=trace(hand,muzzle);
        const auto start=obstruction.hit?obstruction.point+obstruction.normal*.025f:muzzle;
        const auto sameKind=[&](const SupplyBag& bag){return bag.kind==item.kind;};
        if(std::count_if(bags.begin(),bags.end(),sameKind)>=item.maxPlaced)
            bags.erase(std::find_if(bags.begin(),bags.end(),sameKind));
        bags.push_back({start,obstruction.hit?obf2::Vec3f{}:direction*item.velocity,
            item.kind,item.model,item.triggerRadius,item.pickupStrength,item.armingTime,item.lifetime,
            std::atan2(-direction.x,direction.z)});
        abilityCharge=std::max(0.f,abilityCharge-item.abilityCost);
    }

    void advanceBags(float dt,obf2::Vec3f feet,float height){
        if(!(dt>0) || !std::isfinite(dt))return;
        dt=std::min(dt,.05f);
        auto nearestBodyPoint=[](obf2::Vec3f point,obf2::Vec3f bodyFeet,float bodyHeight){
            return obf2::Vec3f{bodyFeet.x,std::clamp(point.y,bodyFeet.y+.1f,bodyFeet.y+bodyHeight),bodyFeet.z};
        };
        const bool playerPresent=encounter.alive() && (!round.running() || playerDeployed);
        const auto& standings=encounter.scores().standings();
        auto supplySoldiers=[&](obf2::Vec3f position,float radius,ItemKind kind,float strength,bool pickup){
            if(!round.running() || standings.empty())return false;
            bool supplied=false;
            const auto& actors=encounter.enemies();
            for(size_t i=0;i<actors.size();++i){
                const auto& actor=actors[i];
                if(actor.health<=0 || (!pickup && actor.team!=standings.front().team))continue;
                const auto target=nearestBodyPoint(position,actor.feet,physics.standHeight);
                if(obf2::length(position-target)>radius || (pickup && trace(position,target).hit))continue;
                if(encounter.replenishBot(i,kind,strength)){
                    supplied=true;
                    if(pickup)break;
                }
            }
            return supplied;
        };
        const auto& held=weapon().definition;
        bool usingAbility=false;
        if(playerPresent && held.supplyBag() && supplyHand && equipment.armed() && abilityCharge>0){
            const float activeSeconds=held.abilityDrain>0?std::min(dt,abilityCharge/held.abilityDrain):dt;
            const float strength=held.abilityStrength*activeSeconds;
            const auto ownerTarget=nearestBodyPoint(*supplyHand,feet,height);
            if(obf2::length(*supplyHand-ownerTarget)<=held.abilityRadius)
                usingAbility=replenish(held.kind,strength);
            if(supplySoldiers(*supplyHand,held.abilityRadius,held.kind,strength,false))usingAbility=true;
            if(usingAbility)abilityCharge=std::max(0.f,abilityCharge-held.abilityDrain*activeSeconds);
        }
        if(!usingAbility)abilityCharge=std::min(1.f,abilityCharge+dt*equipment.kit().abilityRestoreRate);
        for(auto& bag:bags){
            bag.life-=dt;
            if(bag.life<=0)continue;
            bag.armRemaining=std::max(0.f,bag.armRemaining-dt);
            if(!bag.resting){
                auto next=bag.position+bag.velocity*dt;
                next.y-=.5f*physics.gravity*dt*dt;
                bag.velocity.y-=physics.gravity*dt;
                const auto contact=trace(bag.position,next);
                bag.position=next;
                if(contact.hit){
                    bag.position=contact.point+contact.normal*.025f;
                    // Approximate the bag settling on terrain or bouncing off a wall.
                    bag.velocity=(bag.velocity-contact.normal*(1.2f*obf2::dot(bag.velocity,contact.normal)))*.5f;
                    bag.resting=contact.normal.y>.55f && obf2::length(bag.velocity)<1;
                }
            }
            const auto target=nearestBodyPoint(bag.position,feet,height);
            const bool inReach=obf2::length(bag.position-target)<=bag.radius;
            // The owner's release begins inside the pickup radius.
            if(!inReach || bag.resting)bag.ownerCanCollect=true;
            if(bag.armRemaining>0)continue;
            const bool ownerPickup=bag.ownerCanCollect && playerPresent && inReach &&
                !trace(bag.position,target).hit && replenish(bag.kind,bag.strength);
            if(ownerPickup || supplySoldiers(bag.position,bag.radius,bag.kind,bag.strength,true))bag.life=0;
        }
        std::erase_if(bags,[](const SupplyBag& bag){return bag.life<=0;});
    }
    OriginalHud hud;
    float spawnYaw=0;
    bool playerDeployed=false;
    unsigned deploymentSerial=0;
    bool clearVehicleExit(obf2::Vec3f point)const{
        if(level.groundContactAt(point).height>=point.y-.5f)return false;
        std::vector<obf2::server::MeshContact> contacts;
        for(float height:obf2::server::soldierSphereHeights(physics)){
            collision->sphereContacts(point+obf2::Vec3f{0,height,0},{},physics.radius,contacts);
            for(const auto& c:contacts)
                if(c.depth<-.0001f && c.normal.y<physics.feetContactNormal)return false;
            contacts.clear();
        }
        return true;
    }
    bool spaceForStandingSoldier(obf2::Vec3f at)const{
        std::vector<obf2::server::MeshContact> contacts;
        for(int i=0;i<5;++i){
            collision->sphereContacts(at+obf2::Vec3f{0,.29f+i*.285f,0},{},.28f,contacts);
            for(const auto& c:contacts)if(c.normal.y<.65f)return false;
            contacts.clear();
        }
        return true;
    }
    bool safePlayerSpawn(obf2::Vec3f at,obf2::Vec3f& result)const{
        const auto terrain=level.groundContactAt(at);
        if(terrain.normal.y<.65f||!std::isfinite(at.y)||at.y<terrain.height-1)return false;
        float surface=terrain.height,mesh=surface;
        // Resolve near the authored height, so rooftop/bridge spawn points do
        // not get flattened onto terrain underneath the structure.
        if(collision->groundHeight(at+obf2::Vec3f{0,.5f,0},3,.65f,&mesh))surface=std::max(surface,mesh);
        if(at.y-surface>2.5f||surface-at.y>.5f)return false;
        at.y=surface+.02f;
        if(!spaceForStandingSoldier(at))return false;
        result=at;return true;
    }
    bool groundForEnemy(obf2::Vec3f at,obf2::Vec3f& result)const{
        const auto terrain=level.groundContactAt(at);if(terrain.normal.y<.88f)return false;
        at.y=terrain.height;float surface=at.y;
        if(collision->groundHeight(at+obf2::Vec3f{0,.45f,0},.5f,.75f,&surface))at.y=std::max(at.y,surface);
        if(!spaceForStandingSoldier(at))return false;
        result=at;return true;
    }
    bool enemyPassage(obf2::Vec3f from,obf2::Vec3f to)const{
        const float distance=obf2::length(to-from);if(distance>200)return false;
        int steps=std::max(1,int(std::ceil(distance/.3f)));auto previous=from;
        std::vector<obf2::server::MeshContact> contacts;
        for(int step=1;step<=steps;step++){
            obf2::Vec3f next;if(!groundForEnemy(from+(to-from)*(float(step)/steps),next)||std::abs(next.y-previous.y)>.22f)return false;
            for(int i=0;i<5;i++){
                collision->sphereContacts(previous+obf2::Vec3f{0,.29f+i*.285f,0},next-previous,.28f,contacts);
                for(const auto& c:contacts)if(c.normal.y<.65f)return false;
                contacts.clear();
            }
            previous=next;
        }
        return std::abs(previous.y-to.y)<.1f;
    }
};

Bf2World::Bf2World() : state_(std::make_unique<State>()) {}
Bf2World::~Bf2World() = default;

void Bf2World::load(const std::string& dataDirectory, WorldPoint origin,LoadProgress progress,const LevelChoice& map) {
    auto report=[&](double value,const char* stage){if(progress)progress(value,stage);};
    report(0,"Opening map archives");
    auto& s = *state_;
    s.origin = {origin.x, origin.y, origin.z};
    const auto started = std::chrono::steady_clock::now();
    // Keep transferred files directly in NativeActivity's app-owned directory.
    // ADB-created subdirectories on this Quest are shell-owned with mode 2770,
    // which makes their contents unreadable by the app despite correct hashes.
    const auto mod = std::filesystem::path(dataDirectory);
    std::string error;
    if (!s.files.mountArchive(mod / "Objects_server.zip", "Objects", &error)) {
        const auto name = (mod / "Objects_server.zip").string();
        errno = 0;
        FILE* file = std::fopen(name.c_str(), "rb");
        WORLD_LOG("ARCHIVE fopen=%d errno=%d", file != nullptr, errno);
        if (file) { std::fseek(file, 0, SEEK_END); WORLD_LOG("ARCHIVE bytes=%ld", std::ftell(file)); std::fclose(file); }
        mz_zip_archive archive{};
        const bool opened = mz_zip_reader_init_file(&archive, name.c_str(), 0);
        WORLD_LOG("ARCHIVE miniz=%d reason=%s", opened, mz_zip_get_error_string(mz_zip_get_last_error(&archive)));
        if (opened) mz_zip_reader_end(&archive);
        throw std::runtime_error(error);
    }
    // This milestone uses the original server and level archives, unmodified.
    // Client textures are still supplied by the scene converter separately.
    const auto booster=mod/"Booster_server.zip";
    if(installed_maps::requiresBooster(map.folder)){
        if(!s.files.mountArchive(booster,"Objects",&error))throw std::runtime_error(error);
    }else if(std::filesystem::is_regular_file(booster)){
        // A failed optional booster transfer must not prevent a stock level from loading.
        if(!s.files.mountArchive(booster,"Objects",&error))WORLD_LOG("Ignoring incomplete optional booster: %s",error.c_str());
    }
    for (std::string suffix : {"_server.zip", "_client.zip"}) {
        const std::string archive=std::string(map.archive)+suffix;
        if (!s.files.mountArchive(mod / archive, "", &error))
            throw std::runtime_error(error);
        if (!s.files.mountArchive(mod / archive, std::string("Levels/")+map.folder, &error))
            throw std::runtime_error(error);
    }
    auto level = obf2::level::loadLevel(s.files, map.folder, &error);
    if (!level) throw std::runtime_error(error);
    s.level = std::move(*level);
    obf2::con::Interpreter density(s.files,[&](const obf2::con::Command& c){
        if(c.lowerPath=="gamelogic.setteamflag"){
            const auto team=c.argInt(0);
            const auto model=controlFlagModel(obf2::normalizeAssetPath(c.argStr(1)));
            if(!team || *team<0 || *team>2 || !model)
                throw std::runtime_error("Unsupported authored control-point flag: "+std::string(c.argStr(1)));
            s.flagModels[*team]=*model;
        }
        if(c.lowerPath=="physics.airdensityzeroatheight"){
            const auto h=c.argFloat(0);
            if(h && std::isfinite(*h) && *h>0)s.densityZeroHeight=*h;
        }
    });
    density.runFile(std::string("Levels/")+map.folder+"/Init.con");
    const auto& light=s.level.lighting;
    auto& soldier=s.soldierLighting;
    soldier.sky=light.skyColor;
    soldier.ambient=light.ambientColor;
    soldier.sun=light.enableSun?light.sunColor:obf2::Vec3f{};
    soldier.direction=light.sunDirection;
    soldier.size=light.hemiMapSize;
    soldier.bias=light.hemiLerpBias;
    // The level reader retains the authored texture and size. Read its center
    // from the same command so translated maps sample the proper ground texels.
    bool hasCenter=false;
    obf2::con::Interpreter sky(s.files,[&](const obf2::con::Command& c){
        if(c.lowerPath!="hemimapmanager.setbasehemimap")return;
        auto center=c.argVec3(1);
        hasCenter=center.has_value();
        if(center)soldier.center={center->x,center->y,center->z};
    });
    sky.runFile(std::string("Levels/")+map.folder+"/Sky.con");
    if(!hasCenter || !(soldier.size>0) || light.baseHemiMap.empty())
        throw std::runtime_error(std::string("Invalid soldier hemisphere map on ")+map.folder);
    auto groundPath=obf2::normalizeAssetPath(light.baseHemiMap);
    if(!groundPath.ends_with(".dds"))groundPath+=".dds";
    auto ground=s.files.read(groundPath);
    if(!ground)throw std::runtime_error("Missing soldier hemisphere texture "+groundPath);
    soldier.groundMap=std::move(*ground);
    WORLD_LOG("ENGINE level=%s heightmap=%d scale=%.7f/%.7f/%.7f objects=%zu mounts=%zu",
              s.level.name.c_str(), s.level.primary.size, s.level.primary.scale.x,
              s.level.primary.scale.y, s.level.primary.scale.z, s.level.objects.size(), s.files.mountCount());
    report(.15,"Loading game objects");
    s.registry = obf2::session::buildRegistry(s.files);
    s.basePhysics = obf2::server::loadPhysicsConstants(s.files);
    s.countermeasures.load(s.registry,s.origin,s.basePhysics.gravity);
    if(!s.files.mountArchive(mod/"Weapon_audio.zip","Objects",&error))throw std::runtime_error(error);
    if(!s.files.mountArchive(mod/"Enemy_audio.zip","Objects",&error))throw std::runtime_error(error);
    if(!s.files.mountArchive(mod/"Equipment_audio.zip","Objects",&error))throw std::runtime_error(error);
    if(!s.files.mountArchive(mod/"Soldier_audio.zip","",&error))throw std::runtime_error(error);
    if(!s.files.mountArchive(mod/"Map_audio.zip","",&error))throw std::runtime_error(error);
    s.ambient.load(s.files,map.folder);
    s.soundTweaks.emplace(s.files);
    loadPlacedAmbience(s.ambient,s.files,s.registry,s.level.objects,*s.soundTweaks);
    s.cabin.load(s.files,s.registry,*s.soundTweaks);
    s.horns.load(s.files,s.registry,*s.soundTweaks);
    s.soundSettings.load(s.files);
    s.injuryVoice=loadInjuryVoice(s.files);
    s.soldierVoices.clear();
    const auto engagement=loadInfantryEngagements(s.files);
    s.soldierProfiles.clear();
    for(int team:{1,2})s.soldierProfiles.merge(readSoldierHitProfiles(dataDirectory+"/"+armyName(team)+"-medic.hitposes"));
    s.soldierMaterials.load(dataDirectory+"/materialManagerSettings.con");
    std::set<int> bodyMaterials;
    for(const auto& [name,profile]:s.soldierProfiles)
        for(const auto& bone:profile.bones)bodyMaterials.insert(bone.material);
    Encounter::KitHitProfiles kitProfiles{};
    for(int team=1;team<=2;team++)for(int k=0;k<7;k++){
        auto* kit=s.registry.find(s.level.kits[team][k]);
        if(!kit)throw std::runtime_error("Missing original kit: "+s.level.kits[team][k]);
        auto soldierName=obf2::normalizeAssetPath(s.level.kitSoldiers[team][k]);
        auto profile=s.soldierProfiles.find(soldierName);
        if(profile==s.soldierProfiles.end())throw std::runtime_error("Missing collision poses for "+soldierName);
        kitProfiles[team][k]=&profile->second;
        const auto* mover=s.registry.find(soldierName);
        if(!mover)throw std::runtime_error("Missing bot soldier template: "+soldierName);
        auto& physics=s.botPhysics[team][k];
        physics=s.basePhysics;
        if(auto mass=mover->number("mass"))physics.mass=*mass;
        if(auto drag=mover->number("drag"))physics.drag=*drag;
        auto [voiceSlot,added]=s.soldierVoices.try_emplace(soldierName);
        if(added)voiceSlot->second=loadSoldierVoices(s.files,*mover);
        for(auto& child:kit->children){
            auto* item=s.registry.find(child.name);
            if(!item || item->className!="GenericFireArm")continue;
            auto index=item->number("itemIndex").value_or(-1);
            if(index!=2 && index!=3)continue;
            const int slot=index==3?0:1;
            auto& weapon=s.kitWeapons[team][k][slot];
            weapon=loadItemDefinition(s.registry,s.files,item->name,false);
            const auto ai=obf2::normalizeAssetPath(item->text("aiTemplate"));
            const auto found=engagement.find(ai);
            if(found==engagement.end() || !(found->second.minimum>=0 && found->second.maximum>found->second.minimum))
                throw std::runtime_error("Missing infantry engagement ranges for "+item->name+" ("+ai+")");
            weapon.aiMinRange=found->second.minimum;
            weapon.aiMaxRange=found->second.maximum;
            weapon.aiFiringPose=found->second.firingPose;
            if(!s.botSounds.contains(weapon.name))
                s.botSounds.emplace(weapon.name,loadBotWeaponSounds(s.registry,s.files,*item));
        }
        for(const auto& weapon:s.kitWeapons[team][k])
            if(weapon.name.empty())throw std::runtime_error("Missing primary or pistol in "+kit->name);
    }
    s.encounter.setSoldierCollision(kitProfiles,s.soldierMaterials);
    s.encounter.setBotPoseSpeeds(s.basePhysics.runSpeed,s.basePhysics.crouchSpeed,s.basePhysics.crawlSpeed);
    s.equipment.load(s.registry,s.files,dataDirectory+"/"+equipmentAssetPrefix(armyName(2))+"equipment-models.txt",s.level.kits[2]);
    TerrainMaterials groundMaterials;
    groundMaterials.load(s.files,s.level,map.folder);
    const auto terrainSurfaces=groundMaterials.ids();
    std::set<int> projectiles;
    for(const auto& kit:s.equipment.kits())for(const auto& item:kit.slots)
        if(!item.empty())projectiles.insert(s.equipment.definition(item).projectileMaterial);
    for(int team:{1,2})for(const auto& kit:s.kitWeapons[team])for(const auto& weapon:kit)
        projectiles.insert(weapon.projectileMaterial);
    obf2::game::Registry impactTemplates;
    obf2::con::Interpreter impacts(s.files,[&](const obf2::con::Command& c){impactTemplates.feed(c);});
    if(!impacts.runFile("Common/Material/ImpactSounds.con"))throw std::runtime_error("Missing original impact sound definitions");
    s.footsteps.loadRecordings(s.files,impactTemplates,*s.soundTweaks,s.soldierMaterials);
    for(const auto& [name,_]:s.soldierVoices)
        s.footsteps.addSoldier(s.files,*s.registry.find(name),*s.soundTweaks);
    for(const auto& kit:s.equipment.kits())for(const auto& name:kit.slots)
        if(!name.empty())s.footsteps.addItem(s.files,*s.registry.find(name));
    s.impactSounds.clear();
    s.groundSounds.clear();
    s.groundRecordings.clear();
    for(const auto& [pair,name]:s.soldierMaterials.contactSounds()){
        if(name.starts_with("S_GroundContact_")){
            auto found=s.groundRecordings.find(name);
            if(found==s.groundRecordings.end()){
                const auto* sound=impactTemplates.find(name);
                if(!sound)throw std::runtime_error("Missing original ground-contact sound "+name);
                auto recording=loadVoiceBank(s.files,*sound,s.soundTweaks->forSound(name));
                if(recording.clips.size()!=1 || recording.clips[0].channels!=1 || !recording.clips[0].spatial ||
                   recording.clips[0].loopCount!=0)
                    throw std::runtime_error("Unsupported ground-contact recording "+name);
                found=s.groundRecordings.emplace(name,CarGroundRecording{std::move(recording.clips.front()),
                    readSoundEnvelope(std::string(sound->text("volumeEnvelope"))),
                    readSoundEnvelope(std::string(sound->text("pitchEnvelope")))}).first;
            }
            s.groundSounds.emplace(pair,&found->second);
            continue;
        }
        const bool projectileImpact=projectiles.contains(pair.first);
        if((!bodyMaterials.contains(pair.second) && !projectileImpact) || s.impactSounds.contains(name))continue;
        const auto* sound=impactTemplates.find(name);
        if(!sound){
            if(bodyMaterials.contains(pair.second) || (terrainSurfaces.contains(pair.second) && projectileImpact))
                throw std::runtime_error("Missing impact sound template "+name);
            continue;
        }
        try{s.impactSounds.emplace(name,loadVoiceBank(s.files,*sound));}
        catch(...){
            if(bodyMaterials.contains(pair.second) || (terrainSurfaces.contains(pair.second) && projectileImpact))throw;
        }
    }

    s.applySoldier(2,s.equipment.selectedKit());

    // The full-map import and collision must use the same original templates.
    // Reject the old bounded test payload rather than spawning into empty space.
    std::ifstream visibleFile(dataDirectory+"/"+map.stem+"-visible-templates.txt");
    if (!visibleFile) throw std::runtime_error("Visible-template manifest missing");
    std::string coverage;std::getline(visibleFile,coverage);
    if(!coverage.empty()&&coverage.back()=='\r')coverage.pop_back();
    if(coverage!=std::string("BF2QUEST_MAP_COVERAGE 1 ")+map.folder)throw std::runtime_error("Map scene and collision manifest differ");
    std::unordered_set<std::string> visible;
    for (std::string line; std::getline(visibleFile, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) visible.insert(obf2::normalizeAssetPath(line));
    }
    std::vector<obf2::level::StaticObject> placed;
    for (const auto& object : s.level.objects) {
        if (visible.contains(obf2::normalizeAssetPath(object.templateName))) placed.push_back(object);
    }
    report(.35,"Building collision geometry");
    s.library = std::make_unique<obf2::server::CollisionLibrary>(s.files, s.registry);
    // Include placed vegetation that has authored vehicle collision geometry.
    s.driveSurfaces.build(*s.library,s.registry,placed,nullptr,{},obf2::mesh::ColType::Vehicle);
    std::erase_if(placed,[](const auto& object){return object.isOvergrowth;});
    s.collision = obf2::server::buildCollisionWorld(*s.library, placed);
    s.driveMaterials.load(mod);
    s.driveTerrain=groundMaterials;
    s.projectiles.build(*s.library,s.registry,placed,&s.level,std::move(groundMaterials));
    WORLD_LOG("PROJECTILE world triangles=%zu; native projectile layers and terrain",s.projectiles.triangleCount());
    if (s.collision->triangleCount() == 0) throw std::runtime_error("No BF2 collision geometry loaded");
    const float sourceGround = s.level.groundContactAt(s.origin).height;
    // Catch axis/origin/height-scale mistakes at the integration boundary.
    if (std::abs(sourceGround - s.origin.y) > 0.1f)
        throw std::runtime_error("Native terrain and rendered scene origin disagree");
    report(.65,"Reading native navigation and spawn points");
    auto gameplay=obf2::level::loadGameplayObjects(s.files,map.folder,"sp1",16,&error);
    if(!gameplay)throw std::runtime_error("Original control-point data missing: "+error);
    s.gameplay=*gameplay;
    s.padTiming=loadVehiclePadTiming(s.files,map.folder,s.gameplay);
    for(size_t i=0;i<s.gameplay.spawners.size();++i)
        for(const auto& [team,name]:s.gameplay.spawners[i].templateByTeam)
        {
            s.helicopterAudio.add(s.files,s.registry,*s.soundTweaks,i,name);
            s.fixedWingAudio.add(s.files,s.registry,*s.soundTweaks,i,name);
        }

    s.encounter.scores().load(dataDirectory+"/infantry-round.con");
    s.round.configure(s.gameplay,RoundRules::load(s.files,dataDirectory+"/round-settings.con",map.folder));
    s.roundNav.load(s.files,s.gameplay,map.folder,placed,s.registry,*s.collision,s.round.settings(),s.level,s.basePhysics);
    for(const auto& spawn:gameplay->spawnPoints){
        if(!spawn.active || spawn.onlyForHuman)continue;
        obf2::Vec3f at;
        if(!s.safePlayerSpawn(spawn.position+spawn.offset,at))continue;
        s.botSites.push_back({spawn.controlPointId,at});
    }
    const obf2::level::ControlPoint* objective=nullptr;float nearest=std::numeric_limits<float>::infinity();
    for(const auto& p:gameplay->controlPoints){float d=obf2::length(p.position-s.origin);if(!p.unableToChangeTeam&&d<nearest){objective=&p;nearest=d;}}
    if(!objective)throw std::runtime_error("No original capture point in current scene");
    s.objective.configure(*objective);s.encounter.requireObjective(true);
    WORLD_LOG("OBJECTIVE original=%s id=%d position=%.2f/%.2f/%.2f radius=%.1f raise=%.1f lower=%.1f",objective->nameKey.c_str(),objective->id,objective->position.x,objective->position.y,objective->position.z,objective->radius,objective->timeToGetControl,objective->timeToLoseControl);
    report(.9,"Loading deployment and HUD");
    if(!s.files.mountArchive(mod/"Interface.zip","",&error))throw std::runtime_error(error);
    PilotMouseMap* activeMap=nullptr;
    s.pilotMouseMap={};s.helicopterMouseMap={};s.cameraMouseMap={};
    obf2::con::Interpreter controls(s.files,[&](const obf2::con::Command& c){
        if(c.lowerPath=="controlmap.create"){
            const auto name=obf2::normalizeAssetPath(c.argStr(0));
            activeMap=name=="airplayerinputcontrolmap"?&s.pilotMouseMap:
                name=="helicopterplayerinputcontrolmap"?&s.helicopterMouseMap:
                name=="defaultplayerinputcontrolmap"?&s.cameraMouseMap:nullptr;
        }
        if(!activeMap)return;
        auto& map=*activeMap;
        if(c.lowerPath=="controlmap.mousesensitivity")map.sensitivity=c.argFloat(0).value_or(1.f);
        else if(c.lowerPath=="controlmap.invertmouse")map.invertPitch=c.argInt(0).value_or(0)!=0;
        else if(c.lowerPath=="controlmap.setaxisscale"){
            const auto axis=c.argInt(0);const auto scale=c.argFloat(1);
            if(axis && *axis>=0 && *axis<2 && scale)map.scale[*axis]=*scale;
        }
        else if(c.lowerPath=="controlmap.setyawfactor")map.factor[0]=c.argFloat(0).value_or(1.f);
        else if(c.lowerPath=="controlmap.setpitchfactor")map.factor[1]=c.argFloat(0).value_or(1.f);
        else if(c.lowerPath=="controlmap.addaxistoaxismapping" && obf2::normalizeAssetPath(c.argStr(1))=="idfmouse"){
            const auto deviceAxis=obf2::normalizeAssetPath(c.argStr(2));
            const int axis=deviceAxis=="idaxis_0"?0:deviceAxis=="idaxis_1"?1:-1;
            const auto action=obf2::normalizeAssetPath(c.argStr(0));
            if(action=="c_pipitch")map.pitchAxis=axis;
            if(action=="c_piroll")map.rollAxis=axis;
            if(&map==&s.cameraMouseMap){
                if(action=="c_pimouselookx")map.rollAxis=axis;
                if(action=="c_pimouselooky")map.pitchAxis=axis;
            }
        }
    });
    controls.runFile("Settings/Controls.con");
    s.hud.load(s.files,s.level,s.registry);
    reset();
    report(1,"Ready");
    WORLD_LOG("ENGINE READY collisionObjects=%zu triangles=%zu cells=%zu spawnGround=%.5f loadSeconds=%.2f",
              placed.size(), s.collision->triangleCount(), s.collision->cellCount(), sourceGround,
              std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count());
}

void Bf2World::reset() {
    state_->countermeasures.reset();
    state_->jetBoostSprites.clear();state_->jetSpriteSerial=0;
    auto& s = *state_;
    s.body = {};
    s.footsteps.reset();
    s.pendingFootsteps.clear();
    s.body.position = s.origin;
    const auto ground = s.level.groundContactAt(s.origin);
    s.body.position.y = ground.height;
    s.body.groundNormal = ground.normal;
    s.body.onGround = true;
    s.body.acceleration.y = -s.physics.gravity;
    s.previous = s.body.position;
    s.swim = {};
    s.clock = {};
    s.sprint = s.sprintDefaults;
    s.jumpPending = s.sprintLastTick = false;
    s.equipment.reset();s.bullets.clear();s.visuals.clear();s.lights.clear();
    s.encounter.reset();s.botBodies.clear();s.botClocks.clear();s.pendingBotFootsteps.clear();s.objective.reset();s.hits=0;
    s.pendingPaddles.reset();s.bags.clear();s.abilityCharge=1;s.supplyHand.reset();
    s.playerDeployed=false;s.round.stop();s.spawnRequest.reset();s.lastChoice.reset();s.siteCursor=0;
    for(auto it=s.assetColliders.rbegin();it!=s.assetColliders.rend();++it)if(*it)s.collision->removeMovable(**it);
    s.movingMarkersDirty=false;s.assetColliders.clear();s.assetProjectiles={};s.boats.clear();s.cars.clear();s.groundSeconds=0;s.groundTicks=0;
    s.optics.clear();s.clearCameraInput();s.occupiedVehicle.reset();s.vehicleGroups.clear();s.assets.clear();s.jetDrives.clear();s.jetWings.clear();s.jetBodies.clear();s.jetSurfacePoses.clear();s.rotorFrames.clear();s.pilotMouse={};s.engineSeconds=0;s.emptySpawners.clear();s.explosives.clear();s.recentExplosions.clear();s.vehicleCombat.clear();s.parachute.reset();++s.assetRevision;
    s.hud.manager().updateMapAssets(s.registry,{});
}

void Bf2World::beginRound(){
    reset();auto& s=*state_;s.round.start();
    s.padCountdown.clear();
    for(size_t i=0;i<s.padTiming.size();++i){
        s.emptySpawners.push_back(i);
        s.padCountdown.push_back(s.padTiming[i].initialSeconds());
    }
    s.spawnAvailableAssets(0.f);
    for(const auto& asset:s.assets){
        s.vehicleCombat[asset.spawner]=refractor::VehicleCombatState::buildFromRegistry(
            s.registry,asset.templateName,asset.position,asset.rotation);
    }
    std::vector<Enemy> roster;
    const int botCount=std::clamp(s.botTuning.targetBotCount(),1,31);
    const int pTeam=(s.playerTeam==1)?1:2;
    const int enemyTeam=3-pTeam;
    for(int i=0;i<botCount;i++){
        Enemy bot;bot.team=(i%2)?pTeam:enemyTeam;bot.kit=(i/2)%7;auto site=s.nextBotSite(bot.team,roster);
        if(site)bot.feet=*site;else{bot.health=0;bot.deathCharged=true;}
        const float pace=s.botTuning.reactionScale();
        bot.think=.1f*i*pace;bot.cooldown=.1f*i*pace;roster.push_back(bot);
    }
    s.encounter.startConquest(roster,s.kitWeapons);
}
const ConquestRound& Bf2World::round()const{return state_->round;}
const std::vector<RoundAsset>& Bf2World::roundAssets()const{return state_->assets;}
bool Bf2World::inVehicle()const{return state_->occupiedVehicle.has_value();}
std::optional<std::size_t> Bf2World::occupiedVehicleIndex()const{return state_->occupiedVehicle;}
int Bf2World::occupiedSeat()const{return inVehicle()?state_->seatNumber:-1;}
void Bf2World::advanceCountermeasures(float elapsed,bool input){
    auto& s=*state_;
    if(!s.round.running()||s.round.winner())return;
    s.countermeasures.advance(elapsed,s.assets,s.occupiedVehicle,occupiedSeat(),input&&s.encounter.alive(),
        [&](obf2::Vec3f from,obf2::Vec3f to){return s.projectiles.trace(from,to);});
}
const std::vector<VehicleCountermeasurePose>& Bf2World::countermeasurePoses()const{
    return state_->countermeasures.poses();
}
const std::vector<VehicleSpritePose>& Bf2World::jetBoostSprites()const{return state_->jetBoostSprites;}
std::int64_t Bf2World::countermeasureTimeNs()const{return state_->countermeasures.timeNs();}
bool Bf2World::aimedVehicleSeat()const{
    if(!inVehicle())return false;
    const auto& s=*state_;const auto& rig=*s.assets.at(*s.occupiedVehicle).driver;
    return s.seatNumber?rig.passengers.at(s.seatNumber-1).aimedSeat:rig.aimedSeat;
}
bool Bf2World::freeLookSeat()const{
    if(!inVehicle())return false;
    const auto& s=*state_;const auto& rig=*s.assets.at(*s.occupiedVehicle).driver;
    return s.seatNumber?(rig.passengers.at(s.seatNumber-1).landLookSeat||personalWeaponSeat()):rig.landLookSeat;
}
bool Bf2World::personalWeaponSeat()const{
    if(occupiedSeat()<=0)return false;
    const auto& s=*state_;const auto& rig=*s.assets.at(*s.occupiedVehicle).driver;
    static constexpr std::string_view names[]={
#include "pcvr/PassengerWeaponProfiles.inl"
    };
    const auto& name=rig.passengers.at(s.seatNumber-1).name;
    return std::find(std::begin(names),std::end(names),name)!=std::end(names);
}
int Bf2World::vehicleWeaponGroup()const{
    if(!inVehicle())return 0;
    const auto& s=*state_;const auto& asset=s.assets.at(*s.occupiedVehicle);
    auto found=s.vehicleGroups.find({asset.spawner,s.seatNumber});
    if(found!=s.vehicleGroups.end())return found->second;
    const auto& rig=*asset.driver;
    const auto& items=s.seatNumber?rig.passengers.at(s.seatNumber-1).items:rig.items;
    int first=0;
    for(const auto& item:items)if(item.itemIndex>0 && (!first||item.itemIndex<first))first=item.itemIndex;
    return first;
}
bool Bf2World::nextVehicleWeapon(){
    if(!inVehicle()||personalWeaponSeat()||!state_->encounter.alive()||state_->round.winner())return false;
    auto& s=*state_;const auto& asset=s.assets.at(*s.occupiedVehicle);const auto& rig=*asset.driver;
    const auto& items=s.seatNumber?rig.passengers.at(s.seatNumber-1).items:rig.items;
    std::set<int> groups;
    for(const auto& item:items)if(item.itemIndex>0)groups.insert(item.itemIndex);
    if(groups.size()<2)return false;
    auto next=groups.upper_bound(vehicleWeaponGroup());
    s.vehicleGroups[{asset.spawner,s.seatNumber}]=next==groups.end()?*groups.begin():*next;
    return true;
}
int Bf2World::playerTeam()const{return state_->playerTeam;}
void Bf2World::setPlayerTeam(int team){state_->playerTeam=(team==1)?1:2;}
void Bf2World::applyGeneralOptions(const GeneralOptions& options){
    state_->botTuning.skill=options.botSkill();
    state_->botTuning.maxBots=options.maxBots();
    state_->botTuning.includeHumans=options.maxBotsIncludeHumans();
}
bool Bf2World::parachuteOpen()const{return state_->parachute.open;}
void Bf2World::setAutoParachute(bool enabled){state_->autoParachute=enabled;}
const std::vector<refractor::ExplosionEvent>& Bf2World::recentExplosions()const{return state_->recentExplosions;}
const std::vector<refractor::SmokeCloud>& Bf2World::smokeClouds()const{return state_->explosives.smokes;}
float Bf2World::occupiedVehicleHealthFraction()const{
    const auto& s=*state_;
    if(!s.occupiedVehicle)return 1.f;
    const auto it=s.vehicleCombat.find(s.assets.at(*s.occupiedVehicle).spawner);
    if(it==s.vehicleCombat.end()||it->second.maxHealth<=0.f)return 1.f;
    return std::clamp(it->second.health/it->second.maxHealth,0.f,1.f);
}
bool Bf2World::fireVehicleWeapon(bool triggerHeld,WorldPoint aimOrigin,WorldPoint aimDirection){
    auto& s=*state_;
    if(!triggerHeld||!s.occupiedVehicle||personalWeaponSeat()||!s.encounter.alive()||s.round.winner())return false;
    const auto& asset=s.assets.at(*s.occupiedVehicle);
    auto it=s.vehicleCombat.find(asset.spawner);
    if(it==s.vehicleCombat.end()){
        it=s.vehicleCombat.emplace(asset.spawner,refractor::VehicleCombatState::buildFromRegistry(
            s.registry,asset.templateName,asset.position,asset.rotation)).first;
    }
    const auto* fired=it->second.tryFire(s.seatNumber,vehicleWeaponGroup());
    if(!fired)return false;
    const obf2::Vec3f origin=toGame(aimOrigin);
    const obf2::Vec3f dir=obf2::normalize({aimDirection.x,aimDirection.y,-aimDirection.z});
    if(fired->explosionRadius>0.f){
        WeaponDefinition proxy;
        proxy.name=fired->templateName;
        proxy.kind=ItemKind::Rocket;
        proxy.velocity=fired->velocity;
        proxy.lifetime=fired->lifetime;
        proxy.damage=fired->damage;
        proxy.explosionRadius=fired->explosionRadius;
        proxy.explosionDamage=fired->explosionDamage>0.f?fired->explosionDamage:fired->damage;
        proxy.gravityModifier=fired->gravityModifier;
        proxy.projectileMaterial=fired->projectileMaterial;
        s.explosives.spawn(proxy,s.playerTeam,0,origin,dir,s.physics.gravity);
    }else{
        s.bullets.push_back({origin,dir*fired->velocity,fired->lifetime,fired->damage,0.f,
            {fired->damage,0.f,0.f},0.f,nullptr,fired->projectileMaterial});
    }
    return true;
}
bool Bf2World::selectVehicleSeat(int index){
    auto& s=*state_;
    if(!inVehicle()||!s.encounter.alive()||s.round.winner()||index<0||index>=8)return false;
    const auto& rig=*s.assets.at(*s.occupiedVehicle).driver;
    if(index>int(rig.passengers.size()))return false;
    if(index && !rig.passengers[index-1].eye(s.localSoldierProfile->cameraY[1]))return false;
    if(index==s.seatNumber)return true;
    s.seatNumber=index;++s.assetRevision;s.clearCameraInput();s.pilotMouse={};pauseWeapon();
    return true;
}
obf2::Mat4 Bf2World::vehicleCamera()const{
    const auto& s=*state_;
    const auto& asset=s.assets.at(s.occupiedVehicle.value());
    const auto& rig=*asset.driver;
    auto camera=s.seatNumber?rig.passengers.at(s.seatNumber-1).eye(s.localSoldierProfile->cameraY[1]):rig.camera;
    if(s.seatNumber){
        auto motion=s.optics.find({asset.spawner,s.seatNumber});
        const auto& optics=rig.passengers.at(s.seatNumber-1).optics;
        if(optics && motion!=s.optics.end())camera=motion->second.camera(*optics);
    }
    return obf2::translation(s.origin*-1.f)*asset.transform()*camera.value();
}

bool Bf2World::useVehicle(float& exitHeading){
    auto& s=*state_;
    if(!s.round.running() || s.round.winner() || !s.playerDeployed || !s.encounter.alive())return false;
    obf2::Vec3f destination{};
    if(s.occupiedVehicle){
        const auto& asset=s.assets.at(*s.occupiedVehicle);
        const auto hull=asset.transform();
        const auto& rig=*asset.driver;
        const auto* passenger=s.seatNumber?&rig.passengers.at(s.seatNumber-1):nullptr;
        const auto& exit=passenger?passenger->exit:rig.exit;
        bool canExit=false;
        for(int i=0;i<(exit.restricted?4:1);++i){
            auto point=exit.candidate(rig.exit,hull,i);
            if(!point)continue;
            destination=*point;
            if(!exit.restricted || s.clearVehicleExit(*point)){
                canExit=true;
                break;
            }
        }
        if(!canExit)return false;
        exitHeading=exit.heading(hull);
        s.occupiedVehicle.reset();
    }else{
        float best=std::numeric_limits<float>::infinity();
        for(size_t index=0;index<s.assets.size();++index){
            const auto& asset=s.assets[index];
            if(!asset.driver || !asset.driver->camera || !asset.driver->exit.primary)continue;
            const auto hull=asset.transform();
            for(const auto& entry:asset.driver->entries){
                const auto delta=obf2::transformPoint(hull*entry.pose,{})-s.body.position;
                const float squared=obf2::dot(delta,delta);
                if(squared<=entry.radius*entry.radius && squared<best){
                    best=squared;
                    s.occupiedVehicle=index;
                    s.seatNumber=0;
                    destination=obf2::transformPoint(hull,{});
                }
            }
        }
        if(!s.occupiedVehicle)return false;
    }
    s.clearCameraInput();s.pilotMouse={};pauseWeapon();
    s.pendingPaddles.reset();s.supplyHand.reset();s.jumpPending=false;
    s.footsteps.reset();s.pendingFootsteps.clear();
    s.body={};s.body.position=destination;s.previous=destination;
    s.body.acceleration.y=-s.physics.gravity;s.swim={};s.clock={};
    s.localPose.walkSpeed=0;
    return true;
}
std::optional<obf2::Vec3f> Bf2World::occupiedVehicleVelocity() const{
    const auto& s=*state_;
    if(!s.occupiedVehicle)return {};
    const auto spawner=s.assets.at(*s.occupiedVehicle).spawner;
    if(auto boat=s.boats.find(spawner);boat!=s.boats.end())return boat->second.chassis.body.velocity;
    if(auto car=s.cars.find(spawner);car!=s.cars.end())return car->second.chassis.body.velocity;
    if(auto jet=s.jetBodies.find(spawner);jet!=s.jetBodies.end())return jet->second.chassis.rigid.body.velocity;
    return {};
}
std::optional<obf2::Vec3f> Bf2World::audioListenerVelocity() const{
    if(!state_->playerDeployed || !state_->encounter.alive())return obf2::Vec3f{};
    if(state_->occupiedVehicle)return occupiedVehicleVelocity();
    return state_->body.velocity;
}
std::optional<GroundEngineTelemetry> Bf2World::occupiedGroundEngine() const{
    const auto& s=*state_;
    if(!s.occupiedVehicle)return {};
    auto car=s.cars.find(s.assets.at(*s.occupiedVehicle).spawner);
    if(car==s.cars.end())return {};
    return car->second.chassis.telemetry();
}
void Bf2World::advanceGroundDrive(float elapsed,float steering,float throttle,bool suppressInput,
                                  GroundDriveObserver observer,void* observerContext,GroundDriveSources sources){
    auto& s=*state_;
    if(!s.round.running() || s.round.winner() || !std::isfinite(elapsed) || elapsed<0)return;
    if(suppressInput){steering=0;throttle=0;}
    constexpr double tick=1./30.;
    constexpr int maxTicksPerCall=10;
    s.groundSeconds=std::min(s.groundSeconds+double(elapsed),tick*maxTicksPerCall);
    int groundSteps=0;
    bool moved=false;
    auto collideHull=[&](auto& chassis,const auto& spec,auto& impacts){
        // PC moving-mesh vertex pass: the origin includes the authored collision-centre offset.
        const VehicleHullSweep hullSweep(chassis.body.position,chassis.body.orientation,
                                         chassis.stepVelocity,spec.collisionOffset,float(tick));
        impacts.clear();
        obf2::Vec3f correction{};
        for(size_t index=0;index<spec.hullVertices.size();++index){
            const auto ray=hullSweep.vertex(spec.hullVertices[index]);
            const auto tip=ray.origin+ray.displacement;
            const auto hit=s.driveSurfaces.traceDisplacement(ray.origin,ray.displacement,false,true);
            if(!hit.hit)continue;
            const auto towardCollider=chassis.body.velocityAt(hit.point)*-1.f;
            const float closingSpeed=vehicleImpactClosingSpeed(hit.normal,towardCollider);
            const float depth=hit.penetration>=0.f?hit.penetration:obf2::dot(hit.point-tip,hit.normal);
            if(depth<=0)continue;
            mergeHullSeparation(correction,hit.normal*depth);
            impacts.push_back({hit.point-chassis.body.position,hit.normal,towardCollider,closingSpeed,
                s.driveMaterials.meanElasticity(spec.hullMaterials[index],hit.material),s.driveMaterials.mean(spec.hullMaterials[index],hit.material)});
        }
        visitVehicleHullTerrain(chassis.body,spec.hull,spec.hullVertices,correction,
            [&](obf2::Vec3f tip){return vehicleGroundContact(s.level,tip);},
            [&](size_t index,obf2::Vec3f point,obf2::Vec3f normal,float){
                const auto relative=chassis.body.velocityAt(point)*-1.f;
                const int material=s.driveTerrain.at(point);
                impacts.push_back({point-chassis.body.position,normal,relative,vehicleImpactClosingSpeed(normal,relative),
                    s.driveMaterials.meanElasticity(spec.hullMaterials[index],material),
                    s.driveMaterials.mean(spec.hullMaterials[index],material)});
            });
        if(!impacts.empty()){
            chassis.body.position=chassis.body.position+correction;
            chassis.pendingImpact=vehicleImpactImpulse(impacts);
        }
        return correction;
    };
    auto moveAsset=[&](auto& asset,size_t i,const AircraftBody& body){
            asset.position=body.position;
            const auto& r=body.orientation;
            constexpr float deg=57.295779513f;
            asset.rotation={deg*std::atan2(r.m[8],r.m[10]),deg*std::asin(std::clamp(-r.m[9],-1.f,1.f)),deg*std::atan2(r.m[1],r.m[5])};
            if(s.occupiedVehicle==i){s.previous=s.body.position;s.body.position=asset.position;}
            moved=true;
    };
    while(s.groundSeconds>=tick && groundSteps++<maxTicksPerCall){
        s.groundSeconds-=tick;
        const double simulationSeconds=++s.groundTicks*tick;
        for(size_t i=0;i<s.assets.size();++i){
            auto& asset=s.assets[i];
            if(auto b=s.boats.find(asset.spawner);b!=s.boats.end()){
                auto& boat=b->second;
                const bool driver=s.occupiedVehicle==i && s.seatNumber==0 && s.encounter.alive();
                boat.chassis.step(boat.spec,driver,std::clamp(steering,-1.f,1.f),std::clamp(throttle,-1.f,1.f),
                                  {},-s.basePhysics.gravity,s.densityZeroHeight,s.level.terrain.seaLevel);
                collideHull(boat.chassis,boat.spec,boat.bodyContacts);
                for(size_t j=0;j<boat.spec.parts.size();++j){
                    const auto& part=boat.spec.parts[j];
                    if(!part.steering)continue;
                    const float angle=boat.chassis.water.steering[j].degrees;
                    if(part.kind==BoatPartType::Wheel)asset.steeringWheelDegrees=angle;
                    if(part.geometryPart<0)continue;
                    const auto key=std::make_pair(asset.spawner,part.geometryPart);
                    if(angle==0)s.jetSurfacePoses.erase(key);
                    else s.jetSurfacePoses[key]=rigidPartDelta(part.attachment,part.steering->wheelRotation(angle));
                }
                moveAsset(asset,i,boat.chassis.body);
                continue;
            }
            auto found=s.cars.find(asset.spawner);
            if(found==s.cars.end())continue;
            auto& spec=found->second.spec;
            auto& chassis=found->second.chassis;
            const bool driver=s.occupiedVehicle==i && s.seatNumber==0 && s.encounter.alive();
            std::array<int,CarChassis::maxWheels> groundSurface;
            groundSurface.fill(-2);
            auto collect=[&](size_t index,const obf2::Mat4& basis,const AircraftBody& body,float dt)
                    ->std::optional<CarWheelContact>{
                const auto& wheel=spec.wheels[index];
                // The hull's last step already moved the visible pose by its collision correction.
                // Test the wheel at the common pre-correction pose, then apply only relative spring travel.
                const auto beforeHullContact=body.position-chassis.lastHullCorrection;
                const auto center=obf2::transformPoint(basis,{})-chassis.lastHullCorrection;
                const auto& axes=body.orientation;
                const auto right=obf2::transformDirection(axes,{1,0,0});
                const auto up=obf2::transformDirection(axes,{0,1,0});
                const auto forward=obf2::transformDirection(axes,{0,0,1});
                SpringTerrainContact contact(center);
                int material=-1;
                for(size_t v=0;v<wheel.contactVertices.size();++v){
                    const auto tip=center+obf2::transformDirection(axes,wheel.contactVertices[v]);
                    VehicleWheelProbe ray{center,tip-center};
                    if(wheel.contactVertices.size()==3)
                        ray=vehicleWheelProbe(unsigned(v),std::abs(wheel.contactVertices.front().y),
                                              beforeHullContact,right,center,up,forward);
                    const auto end=ray.origin+ray.delta;
                    const auto hit=s.driveSurfaces.traceDisplacement(ray.origin,ray.delta,false,true);
                    if(!hit.hit)continue;
                    const auto penetration=hit.penetration>=0.f?hit.penetration:obf2::dot(hit.point-end,hit.normal);
                    if(contact.addMeshContact(hit.point,hit.normal,penetration))material=hit.material;
                }
                for(auto vertex:wheel.contactVertices){
                    const auto direction=obf2::Vec3f{
                        float(double(axes.m[0])*vertex.x+double(axes.m[4])*vertex.y+double(axes.m[8])*vertex.z),
                        float(double(axes.m[1])*vertex.x+double(axes.m[5])*vertex.y+double(axes.m[9])*vertex.z),
                        float(double(axes.m[2])*vertex.x+double(axes.m[6])*vertex.y+double(axes.m[10])*vertex.z)};
                    const auto tip=center+direction;
                    const auto terrain=vehicleGroundContact(s.level,tip);
                    if(contact.add(tip,terrain.height,terrain.normal))material=s.driveTerrain.at(tip);
                }
                if(!contact.count)return std::nullopt;
                groundSurface[index]=material;
                const auto spring=projectSpringContact(contact.normal,contact.correction,chassis.lastHullCorrection);
                return CarWheelContact{contact.surfacePoint,spring.normal,spring.offset*-1.f,
                                       s.driveMaterials.mean(wheel.material,material),
                                       spec.tracked?s.driveMaterials.meanResistance(wheel.material,material):0.f};
            };
            const auto previousPosition=chassis.body.position;
            if(asset.driver){
                const auto& rig=*asset.driver;
                if(rig.wheelPart>=0 && (rig.inputAxis==0 || rig.inputAxis==2) && rig.automaticReset.value_or(false) &&
                   rig.minRotation && rig.maxRotation && rig.acceleration){
                    auto& wheel=found->second.wheel;
                    wheel.advance(rig,driver?std::clamp(steering,-1.f,1.f):0.f,float(tick),
                                  chassis.body.orientation,chassis.body.angularVelocity);
                    asset.steeringWheelDegrees=wheel.degrees;
                    const auto key=std::make_pair(asset.spawner,rig.wheelPart);
                    if(wheel.degrees==0)s.jetSurfacePoses.erase(key);
                    else s.jetSurfacePoses[key]=rigidPartDelta(rig.wheel,rig.wheelRotation(wheel.degrees));
                }
            }
            chassis.step(spec,driver,std::clamp(steering,-1.f,1.f),std::clamp(throttle,-1.f,1.f),
                         -s.basePhysics.gravity,{},collect,s.densityZeroHeight,s.level.terrain.seaLevel);
#if !defined(__ANDROID__)
            if(driver && !spec.waterParts.empty() && std::getenv("BF2_CHECK_WATER")){
                unsigned wheels=0;
                for(int material:groundSurface)if(material!=-2)++wheels;
                std::printf("WATER %llu %u %.9g %.9g %.9g %u\n",
                    static_cast<unsigned long long>(s.groundTicks),wheels,chassis.waterDepth,
                    chassis.water.engine.rpm,chassis.water.engine.load,unsigned(chassis.water.engine.propellerEngaged));
            }
#endif
            chassis.lastHullCorrection=collideHull(chassis,spec,found->second.bodyContacts);
            if(asset.trackUvs)chassis.updateTrackUvs(spec,*asset.trackUvs);
            GroundSoundTick ground{};
            if(spec.groundAudioRoleCount==spec.groundAudioRoles.size()){
                const auto& first=spec.groundAudioRoles[0];
                const auto& second=spec.groundAudioRoles[1];
                auto motion=(chassis.body.position-previousPosition)*30.f;
                for(auto* c:{&motion.x,&motion.y,&motion.z})if(std::abs(*c)<.000001f)*c=0;
                const auto state=found->second.groundSound.advance(first.material,groundSurface[first.wheel],
                    groundSurface[second.wheel],obf2::length(motion));
                if(state.bind){
                    const auto sound=s.groundSounds.find({state.source,state.surface});
                    found->second.selectedGround=sound!=s.groundSounds.end()?sound->second:nullptr;
                }
                ground={state.playing?found->second.selectedGround:nullptr,state.level};
            }
            if(observer && (sources==GroundDriveSources::All || s.occupiedVehicle==i))
                observer(observerContext,{asset.spawner,chassis.telemetry(),chassis.body.velocity,simulationSeconds,i,ground});
            moveAsset(asset,i,chassis.body);
        }
    }
    if(moved){s.syncMovingCollisions(s.cars);s.syncMovingCollisions(s.boats);}
}
const RotorFrames& Bf2World::rotorFrames()const{return state_->rotorFrames;}
const JetSurfacePoses& Bf2World::jetSurfacePoses()const{return state_->jetSurfacePoses;}
void Bf2World::sampleGunnerCamera(float seconds,const std::array<float,2>& countsPerSecond){
    auto& s=*state_;
    if(occupiedSeat()<=0 || !std::isfinite(seconds) || seconds<=0){s.clearCameraInput();return;}
    const auto& rig=*s.assets[*s.occupiedVehicle].driver;
    if(!rig.passengers.at(s.seatNumber-1).optics){s.clearCameraInput();return;}
    for(int i=0;i<2;++i){
        const float v=countsPerSecond[i];
        if(!std::isfinite(v) || !v){s.cameraMouseFraction[i]=0;continue;}
        auto& f=s.cameraMouseFraction[i];
        f+=v*std::min(seconds,.05f);
        const int counts=int(f);
        s.cameraMouseCounts[i]+=counts; f-=counts;
    }
}

void Bf2World::advanceAircraftDrive(float elapsed,float throttleStick,bool suppressInput,JetPilotAxes pilot,
                                    const AircraftStickFrame* rightStick,AircraftSoundObserver observer,void* context){
    auto& s=*state_;
    if(!s.round.running() || s.round.winner() || !std::isfinite(elapsed) || elapsed<0)return;
    const float throttle=suppressInput?0:(throttleStick>.25f?1.f:throttleStick<-.25f?-1.f:0.f);
    if(occupiedSeat()!=0 || !s.jetDrives.contains(s.assets[*s.occupiedVehicle].spawner))s.pilotMouse={};
    else if(rightStick)s.pilotMouse.sample(elapsed,rightStick->x,rightStick->y,rightStick->speed,suppressInput || rightStick->utility);
    else if(suppressInput)s.pilotMouse={};
    constexpr double tick=1.0/30.0;
    constexpr int maxTicksPerCall=10;
    s.engineSeconds=std::min(s.engineSeconds+double(elapsed),tick*maxTicksPerCall);
    int engineSteps=0;
    bool moved=false;
    const auto* pilotMap=&s.pilotMouseMap;
    if(occupiedSeat()==0){
        const auto body=s.jetBodies.find(s.assets[*s.occupiedVehicle].spawner);
        if(body!=s.jetBodies.end() && !body->second.chassis.helicopter.joints.empty())pilotMap=&s.helicopterMouseMap;
    }
    while(s.engineSeconds>=tick && engineSteps++<maxTicksPerCall){
        s.jetBoostSprites.clear();
        s.engineSeconds-=tick;
        const std::array cameraInput{s.cameraMouseMap.axis(s.cameraMouseCounts,s.cameraMouseMap.rollAxis),
                                     s.cameraMouseMap.axis(s.cameraMouseCounts,s.cameraMouseMap.pitchAxis)};
        s.cameraMouseCounts={};
        const auto axes=rightStick?s.pilotMouse.consume(*pilotMap,pilot.yaw):pilot;
        for(size_t i=0;i<s.assets.size();++i){
            auto& craft=s.assets[i];
            auto drives=s.jetDrives.find(craft.spawner);
            if(drives==s.jetDrives.end())continue;
            const bool powered=s.occupiedVehicle==i && s.seatNumber==0 && s.encounter.alive();
            const auto hull=craft.transform();
            auto& wings=s.jetWings.at(craft.spawner);
            auto body=s.jetBodies.find(craft.spawner);
            if(body!=s.jetBodies.end()){
                auto& spec=body->second.spec;
                auto& chassis=body->second.chassis;
                const auto priorPosition=chassis.rigid.body.position;
                if(s.occupiedVehicle==i && s.seatNumber>0 && s.encounter.alive()){
                    const auto& optics=craft.driver->passengers.at(s.seatNumber-1).optics;
                    if(optics){
                        auto& motion=s.optics[{craft.spawner,s.seatNumber}];
                        motion.advance(*optics,chassis.rigid.body.orientation,chassis.rigid.body.angularVelocity,cameraInput,float(tick));
                        if(optics->returningCamera){
                            const auto live=motion.mountPoses(*optics);
                            auto rest=obf2::Mat4::identity();
                            for(size_t joint=0;joint<live.size();++joint){
                                const auto& mount=optics->joints[joint];
                                rest=rest*mount.rest;
                                if(mount.geometryPart>=0)
                                    s.jetSurfacePoses[{craft.spawner,mount.geometryPart}]=live[joint]*inverseJetJoint(rest);
                            }
                        }
                    }
                }
                const auto inputs=powered && !suppressInput?axes:JetPilotAxes{};
#if !defined(__ANDROID__)
                static const bool jetTraceEnabled=std::getenv("BF2_JET_NATIVE_TRACE")!=nullptr;
                if(powered && !drives->second.empty() && jetTraceEnabled){
                    std::printf("APPLIED %s %.9g %.9g %.9g %.9g %d\n",craft.templateName.c_str(),throttle,inputs.yaw,inputs.pitch,inputs.roll,suppressInput);
                }
#endif
                chassis.advanceJoints(spec,inputs.yaw,[&](auto p){
                    return std::max(s.level.terrain.seaLevel,s.level.groundContactAt(p).height);
                });
                chassis.advance(spec,drives->second,wings,powered,throttle,inputs,{},
                                -s.basePhysics.gravity,s.densityZeroHeight,s.level.terrain.seaLevel,
                                powered && !suppressInput && rightStick && !rightStick->utility && rightStick->boost);
                for(const auto& rotor:chassis.helicopter.visualRotors){
                    const auto& motor=*chassis.helicopter.joints[rotor.motor].motor;
                    s.rotorFrames[{craft.spawner,motor.name}]=rotor.phase.frame;
                }
                chassis.pendingImpact=jetHullContact(spec,chassis.rigid.body,priorPosition,s.driveMaterials,
                    chassis.hullCorrection,chassis.hullContacts,
                    [&](auto from,auto to){return s.driveSurfaces.trace(from,to,false,true);},
                    [&](auto position){return vehicleGroundContact(s.level,position);},
                    [&](auto position){return s.driveTerrain.at(position);});
                chassis.collideGear(spec,chassis.hullCorrection,powered,-s.basePhysics.gravity,s.driveMaterials,
                    [&](auto origin,auto delta){return s.driveSurfaces.traceDisplacement(origin,delta,false,true);},
                    [&](auto position){return vehicleGroundContact(s.level,position);},
                    [&](auto position){return s.driveTerrain.at(position);});
                chassis.rigid.body.position=chassis.rigid.body.position+chassis.hullCorrection;
                for(size_t wheel=0;wheel<chassis.gear.size();++wheel){
                    const auto j=spec.springs[wheel].joint;
                    const auto& joint=spec.joints[j];
                    const auto actual=chassis.gearParent(spec,spec.springs[wheel])*obf2::translation(chassis.gear[wheel].localOffset);
                    chassis.joints[j].pose=actual*joint.attachment;
                }
                for(size_t k=0;k<spec.joints.size();++k){
                    const auto& node=spec.joints[k];
                    if(node.geometryPart<0)continue;
                    s.jetSurfacePoses[{craft.spawner,node.geometryPart}]=chassis.joints[k].pose*node.inverseRest;
                }
                const auto& r=chassis.rigid.body.orientation;
                constexpr float degrees=57.295779513f;
                moved=true;
                craft.position=chassis.rigid.body.position;
                craft.rotation={degrees*std::atan2(r.m[8],r.m[10]),degrees*std::asin(std::clamp(-r.m[9],-1.f,1.f)),
                                degrees*std::atan2(r.m[1],r.m[5])};
                if(s.occupiedVehicle==i){s.previous=s.body.position;s.body.position=craft.position;}
            }else{
                for(auto& drive:drives->second)
                    drive.contribution=drive.engine.step(drive.spec,hull,{},s.densityZeroHeight,powered,throttle);
                for(auto& wing:wings)
                    wing.advance(hull,powered&&!suppressInput?axes:JetPilotAxes{},{},{},s.basePhysics.gravity,s.densityZeroHeight);
            }
            if(!drives->second.empty() && body!=s.jetBodies.end()){
                const auto& chassis=body->second.chassis;
                for(auto& drive:drives->second)for(auto& effect:drive.boostSprites){
                    if(!chassis.afterburner.reserve.sprinting){effect.serial=0;effect.ageTicks=0;continue;}
                    if(!effect.serial)effect.serial=++s.jetSpriteSerial;
                    auto toRender=obf2::Mat4::identity();toRender.m[10]=-1;
                    const auto frame=toRender*obf2::translation(s.origin*-1.f)*drive.soundPose(chassis.pose())*effect.mount;
                    s.jetBoostSprites.push_back({effect.serial,effect.bundle,frame,float(effect.ageTicks++)/30.f});
                }
            }
            if(observer){
                const auto pose=craft.transform();
                const auto velocity=body==s.jetBodies.end()?obf2::Vec3f{}:body->second.chassis.rigid.body.velocity;
                if(body!=s.jetBodies.end()){
                    for(const auto& joint:body->second.chassis.helicopter.joints){
                        if(!joint.motor)continue;
                        const auto& motor=*joint.motor;
                        const auto enginePose=pose*joint.localPose*obf2::rotationYawPitchRoll(0,0,motor.roll.pitch);
                        observer(context,{craft.spawner,craft.templateName,motor.name,pose,enginePose,velocity,
                                          motor.rpm,powered,motor.blade});
                    }
                }
                for(const auto& drive:drives->second){
                    const auto source=drive.soundPose(pose);
                    observer(context,{craft.spawner,craft.templateName,drive.name,pose,source,velocity,drive.engine.rpm,powered});
                }
            }
            for(const auto& wing:wings){
                if(wing.geometryPart<0)continue;
                const auto key=std::make_pair(craft.spawner,wing.geometryPart);
                if(wing.control.pitch==0)s.jetSurfacePoses.erase(key);
                else s.jetSurfacePoses[key]=surfaceDelta(wing.mount.position,wing.mount.rotation,wing.control.pitch);
            }
        }
    }
    if(moved)s.syncMovingCollisions(s.jetBodies);
}

unsigned Bf2World::assetRevision()const{return state_->assetRevision;}
bool Bf2World::awaitingSpawn()const{return state_->spawnRequest.has_value();}
void Bf2World::pause() {
    state_->pendingFootsteps.clear();
    auto& s = *state_;
    s.clearCameraInput();s.pilotMouse={};
    s.clock = {};
    s.previous = s.body.position;
    s.jumpPending = false;
    if(!s.round.running())s.encounter.pause();
    s.localPose.walkSpeed=0;
}

void Bf2World::advance(float elapsed, float forward, float strafe, float xrHeading,
                       bool jumpPressed, bool sprintHeld,float trackedEyeDelta) {
    auto& s = *state_;
    if(!s.encounter.alive() || s.round.winner()){pause();return;}
    // The XR frame visits infantry movement before flight. A seated player
    // has no infantry step, but pilot input still belongs to this frame.
    if(s.occupiedVehicle)return;
    s.jumpPending |= jumpPressed;
    const int count = s.clock.take(std::clamp(elapsed, 0.f, .1f), 3);
    const float bfYaw = -xrHeading;
    s.localPose.yaw=bfYaw;
    const obf2::Vec3f facing{std::sin(bfYaw), 0, std::cos(bfYaw)};
    const obf2::Vec3f right{std::cos(bfYaw), 0, -std::sin(bfYaw)};
    for (int i = 0; i < count; ++i) {
        s.previous = s.body.position;
        obf2::server::SoldierIntent intent;
        // Match upstream RemoteWorld::stepBody's sprint/input order. Heading is
        // supplied by the headset for this VR adaptation, not a mouse axis.
        intent.wish = obf2::server::soldierMoveDirection(s.body, forward,
                        s.sprint.sprinting ? 0.f : strafe, facing, right, s.physics);
        intent.forward = facing;
        intent.right = right;
        intent.speed = s.sprint.sprinting ? s.physics.sprintSpeed : s.physics.runSpeed;
        intent.jump = s.jumpPending;
        s.jumpPending = false;
        if (obf2::server::tickSoldier(s.body, s.swim, intent, bfYaw * 57.295779513f,
              s.physics, &s.level, s.collision.get(), obf2::server::kTickTime)) {
            s.sprint.stamina = std::max(0.f, s.sprint.stamina - s.sprint.lossAtJump);
        }
        const float groundY = s.level.groundContactAt(s.body.position).height;
        const auto chute = s.parachute.advance(obf2::server::kTickTime, s.body.onGround, s.swim.swimming,
            jumpPressed, s.autoParachute, std::max(0.f, s.body.position.y - groundY),
            s.body.velocity, forward, strafe, bfYaw);
        if (chute.fallDamage > 0.f && s.playerDeployed) {
            s.encounter.hurtPlayer(chute.fallDamage, 0, s.body.position);
        }
        const bool sprintKey = sprintHeld && forward > 0.f;
        if (sprintKey) obf2::server::sprintMessage(s.sprint, s.sprintLastTick);
        s.sprintLastTick = sprintKey;
        const auto delta=s.body.position-s.previous;
        const float distance=std::hypot(delta.x,delta.z);
        s.localPose.walkDistance+=distance;
        s.localPose.walkSpeed=distance/obf2::server::kTickTime;
        obf2::server::updateSprint(s.sprint, false, s.body.sprintRechargeDelay,
                                  obf2::server::kTickTime);
        if(s.playerDeployed){
            auto surface=localFootstepSurface();
            const bool swimming=s.swim.swimming;
            const auto pose=swimming?3u:unsigned(std::lround(s.localSoldierProfile->trackedStance(trackedEyeDelta)));
            const auto& item=s.weapon().definition.name;
            const std::string_view gait=swimming?s.localSoldierName:(s.equipment.armed()?item:std::string_view{});
            // The water integrator sets position directly and clears its gravity velocity.
            // Use displacement across the actual completed physics tick for the swimmer.
            const auto velocity=swimming?delta*(1.f/obf2::server::kTickTime):s.body.velocity;
            const auto cue=s.footsteps.tick(gait,s.body.position,velocity,bfYaw,pose,s.sprint.sprinting,
                s.body.onGround,surface?surface->material:-1,obf2::server::kTickTime,s.physics.runSpeed);
            if(cue)s.pendingFootsteps.push_back(*cue);
        }
        ++s.ticks;
    }
}

std::vector<PlayerFootstepCue> Bf2World::takePlayerFootsteps(){
    std::vector<PlayerFootstepCue> cues;
    cues.swap(state_->pendingFootsteps);
    return cues;
}

std::vector<Bf2World::BotFootstepCue> Bf2World::takeBotFootsteps(){
    std::vector<BotFootstepCue> cues;
    cues.swap(state_->pendingBotFootsteps);
    return cues;
}

std::optional<obf2::server::SoldierAudioSurface> Bf2World::localFootstepSurface() const {
    const auto& s=*state_;
    if(s.occupiedVehicle || !s.encounter.alive() || s.swim.swimming)return std::nullopt;
    auto contact=s.body.lastAudioSurface;
    using Source=obf2::server::SoldierAudioSurface::Source;
    if(contact.source==Source::Terrain)contact.material=s.driveTerrain.at(contact.position);
    if(contact.material<0)return std::nullopt;
    return contact;
}

float Bf2World::roomFollowSpeed(float trackedEyeDelta) const {
    const auto& s=*state_;
    if(!s.playerDeployed || s.occupiedVehicle || !s.encounter.alive() ||
       s.round.winner() || s.swim.swimming || s.sprint.sprinting)return 0;
    if(std::lround(s.localSoldierProfile->trackedStance(trackedEyeDelta))>=2)return 0;
    // advance() applies the input to the current soldier's normal run speed.
    return s.physics.runSpeed;
}

WorldPoint Bf2World::renderedFeet() const {
    const auto& s = *state_;
    // Interpolate simulation translation only. Fresh HMD/controller poses are
    // composed in the app each display frame and are never smoothed here.
    const float a = std::clamp(s.clock.pending / obf2::server::kTickTime, 0.f, 1.f);
    const auto p = s.previous * (1.f - a) + s.body.position * a;
    return {p.x - s.origin.x, p.y - s.origin.y, -(p.z - s.origin.z)};
}

void Bf2World::logState() const {
    const auto& s = *state_;
    WORLD_LOG("PLAYER ticks=%llu bf2=%.3f,%.3f,%.3f velocity=%.2f,%.2f,%.2f grounded=%d contacts=%d sprint=%d stamina=%.3f",
              s.ticks, s.body.position.x, s.body.position.y, s.body.position.z,
              s.body.velocity.x, s.body.velocity.y, s.body.velocity.z, s.body.onGround,
              s.body.contacts, s.sprint.sprinting, s.sprint.stamina);
    WORLD_LOG("WEAPONSTATE ammo=%d spare=%d reload=%.2f shots=%u reloads=%u impacts=%u live=%zu",
              s.weapon().ammo,s.weapon().spareMagazines,s.weapon().reloadRemaining,s.weapon().shots,s.weapon().reloads,s.hits,s.bullets.size());
    WORLD_LOG("ENCOUNTER phase=%d wave=%u health=%.0f kills=%u totalKills=%u incomingHits=%u",int(s.encounter.phase()),s.encounter.wave(),s.encounter.health(),s.encounter.kills(),s.encounter.totalKills(),s.encounter.damageEvents());
    for(size_t i=0;i<s.encounter.enemies().size();i++){const auto& e=s.encounter.enemies()[i];WORLD_LOG("BOT id=%zu behavior=%d speed=%.2f travelled=%.2f health=%.0f",i,int(e.behavior),e.speed,e.walkDistance,e.health);}
}

Equipment& Bf2World::equipment(){return state_->equipment;}
bool Bf2World::selectKit(unsigned index){
    auto& s=*state_;
    auto phase=s.encounter.phase();
    if(phase!=EncounterPhase::Practice && phase!=EncounterPhase::Dead && phase!=EncounterPhase::Won)return false;
    if(!s.equipment.selectKit(index))return false;
    s.applySoldier(2,index);
    const float stamina=s.sprint.stamina;
    s.sprint=s.sprintDefaults;s.sprint.stamina=stamina;
    return true;
}
bool Bf2World::commitSuicide(OriginalHud::Deployment choice){
    auto& s=*state_;
    if(!s.round.running() || s.round.winner() || !s.playerDeployed || !s.encounter.alive() ||
       (choice.team!=1 && choice.team!=2) || choice.kit<0 || size_t(choice.kit)>=s.equipment.kits().size())return false;
    if(!choice.point && s.lastChoice)choice.point=s.lastChoice->point;
    if(!s.encounter.voluntaryDeath(s.body.position))return false;
    s.occupiedVehicle.reset();
    s.round.voluntaryDeath(s.playerTeam);
    s.fallenPlayer=s.body.position;s.spawnRequest.reset();
    s.bullets.clear();pauseWeapon();
    if(!s.round.winner() && choice.point && s.round.owner(choice.point)==choice.team){
        s.lastChoice=choice;s.spawnRequest=choice;
    }
    WORLD_LOG("DEPLOY suicide nextKit=%d point=%d wait=%d",choice.kit,choice.point,s.round.spawnSecondsLeft());
    return true;
}

bool Bf2World::deploy(const OriginalHud::Deployment& choice,std::string& reason){
    auto& s=*state_;
    if(s.round.running()&&s.round.winner()){reason="The round has ended.";return false;}
    if(choice.team!=1 && choice.team!=2){reason="Select a kit from a playable army.";return false;}
    s.playerTeam=choice.team;
    if(choice.kit<0||size_t(choice.kit)>=std::size(s.level.kits[choice.team])){reason="Invalid kit selection.";return false;}
    const auto name=s.level.kits[choice.team][choice.kit];
    auto& kits=s.equipment.kits();auto kit=std::find_if(kits.begin(),kits.end(),[&](const auto& k){return k.name==name;});
    if(kit==kits.end()){reason="This kit has not been imported.";return false;}
    const auto* point=s.gameplay.controlPoint(choice.point);
    const int owner=s.round.running()?s.round.owner(choice.point):point&&point->id==s.objective.definition().id?s.objective.owner():point?point->team:0;
    if(!point||owner!=choice.team){reason="Choose a spawn point held by your army.";return false;}
    // The original menu retains the next kit/spawn choice. Closing it while
    // alive must not teleport, refill ammunition or restart the round.
    if(s.playerDeployed&&s.encounter.alive()){s.lastChoice=choice;reason.clear();return true;}
    if(s.round.running() && s.round.spawnSecondsLeft()>0){
        s.spawnRequest=choice;reason.clear();return true;
    }
    obf2::Vec3f location;bool found=false;float facing=0;
    for(const auto& spawn:s.gameplay.spawnPoints){
        if(spawn.controlPointId!=choice.point||!spawn.active||spawn.onlyForAI)continue;
        auto p=spawn.position+spawn.offset;
        if(s.safePlayerSpawn(p,location)){found=true;facing=-spawn.rotation.x*.01745329252f;break;}
    }
    if(!found){reason="No unobstructed native spawn is available at that control point.";return false;}
    const bool first=!s.playerDeployed;
    s.occupiedVehicle.reset();
    if(s.round.running())s.encounter.deployConquestPlayer();else if(first){preparePractice();s.encounter.start();}else if(!s.encounter.respawn()){reason="The round is not accepting a respawn.";return false;}
    s.applySoldier(choice.team,choice.kit);
    s.footsteps.reset();s.pendingFootsteps.clear();
    s.equipment.selectKit(unsigned(kit-kits.begin()));s.body={};s.body.position=location;s.previous=location;s.body.onGround=true;s.body.groundNormal=s.level.groundContactAt(location).normal;s.body.acceleration.y=-s.physics.gravity;
    s.swim={};s.clock={};s.sprint=s.sprintDefaults;s.jumpPending=s.sprintLastTick=false;s.bullets.clear();s.visuals.clear();s.lights.clear();s.weapon().cancelInput();
    s.pendingPaddles.reset();s.playerDeployed=true;s.lastChoice=choice;s.spawnRequest.reset();++s.deploymentSerial;
    s.abilityCharge=1;s.supplyHand.reset();
    s.spawnYaw=facing;
    s.localPose={unsigned(choice.kit),-facing};
    WORLD_LOG("DEPLOY originalPoint=%d kit=%s bf2=%.3f/%.3f/%.3f yaw=%.3f",choice.point,name.c_str(),location.x,location.y,location.z,facing);
    reason.clear();return true;
}
const WeaponState& Bf2World::weapon()const{return state_->weapon();}
const PcmClip& Bf2World::botWeaponSound(const BotWeaponCue& cue)const{
    const auto& name=state_->kitWeapons.at(cue.team).at(cue.kit).at(cue.slot).name;
    return state_->botSounds.at(name).at(size_t(cue.type));
}
const SoldierVoiceBank* Bf2World::impactSound(const MaterialImpact& event)const{
    const auto& pairs=state_->soldierMaterials.contactSounds();
    auto it=pairs.find({event.projectile,event.surface});
    if(it==pairs.end())return nullptr;
    auto bank=state_->impactSounds.find(it->second);
    return bank==state_->impactSounds.end()?nullptr:&bank->second;
}
const SoldierVoiceBank& Bf2World::soldierVoice(const SoldierVoiceEvent& event)const{
    const auto& s=*state_;
    if(event.type==SoldierVoice::Injury)return s.injuryVoice;
    if(event.team<1||event.team>2||event.kit<0||event.kit>=s.level.kKitsPerTeam)
        throw std::out_of_range("Invalid kit for soldier audio");
    const auto name=obf2::normalizeAssetPath(s.level.kitSoldiers[event.team][event.kit]);
    return s.soldierVoices.at(name)[event.type==SoldierVoice::Death?0:1];
}
float Bf2World::spawnHeading()const{return state_->spawnYaw;}
unsigned Bf2World::deploymentSerial()const{return state_->deploymentSerial;}
const std::vector<ActiveMuzzleLight>& Bf2World::muzzleLights()const{return state_->lights;}
const std::vector<ShotVisual>& Bf2World::shotVisuals()const{return state_->visuals;}
const std::vector<SupplyBag>& Bf2World::supplyBags()const{return state_->bags;}
float Bf2World::abilityCharge()const{return state_->abilityCharge;}
void Bf2World::pauseWeapon(){state_->weapon().cancelInput();state_->supplyHand.reset();state_->pendingPaddles.reset();
    std::erase_if(state_->visuals,[](const auto& v){return v.tracer && !v.enemy;});}
WeaponFrame Bf2World::advanceWeapon(float elapsed,bool trigger,bool reload,
                                   WorldPoint hand,WorldPoint muzzle,WorldPoint direction,
                                   bool manualOwnsReload,bool manualBlocksFire,const WorldPoint* lightPosition){
    auto& s=*state_;
    auto bf=[&](WorldPoint p){return obf2::Vec3f{p.x+s.origin.x,p.y+s.origin.y,-p.z+s.origin.z};};
    auto xr=[&](obf2::Vec3f p){return WorldPoint{p.x-s.origin.x,p.y-s.origin.y,-(p.z-s.origin.z)};};
    elapsed=std::clamp(elapsed,0.f,.05f);
    std::erase_if(s.visuals,[](const auto& v){return v.tracer && !v.enemy;});
    if(!s.round.running())std::erase_if(s.lights,[&](auto& v){v.life-=elapsed;return v.life<=0;});
    if(!s.round.running())std::erase_if(s.visuals,[&](auto& v){v.life-=elapsed;return v.life<=0;});
    if(!s.encounter.alive() || s.round.winner()){pauseWeapon();s.bullets.clear();return {};}
    auto impact=[&](const ProjectileHit& h){
        const auto point=xr(h.point+h.normal*.003f);
        // Temporary surface marker: visual feedback, not BF2's final effects.
        s.visuals.push_back({point,point,{h.normal.x,h.normal.y,-h.normal.z},.65f,true});++s.hits;
    };
    const auto& item=s.weapon().definition;
    if(item.supplyBag()&&s.equipment.armed()&&!s.occupiedVehicle)s.supplyHand=bf(hand);
    else s.supplyHand.reset();
    const bool paddles=item.kind==ItemKind::Defibrillator && s.equipment.armed();
    if(!paddles)s.pendingPaddles.reset();
    const bool canUse=(!item.supplyBag() && !paddles)||(s.abilityCharge>=item.abilityCost && !s.pendingPaddles);
    const bool handheld=s.equipment.armed() && (!s.occupiedVehicle || personalWeaponSeat());
    auto result=s.weapon().advance(elapsed,trigger&&handheld,reload&&handheld,canUse&&(!s.occupiedVehicle||personalWeaponSeat()),
                                   manualOwnsReload,manualBlocksFire);
    if(result.shot)s.flash(lightPosition?*lightPosition:muzzle,item.muzzleLight);
    bool discharge=false;
    if(s.pendingPaddles){
        *s.pendingPaddles-=elapsed;
        if(*s.pendingPaddles<=0){s.pendingPaddles.reset();discharge=true;}
    }
    if(result.shot && paddles){
        s.pendingPaddles=item.launchDelay;
        s.abilityCharge=std::max(0.f,s.abilityCharge-item.abilityCost);
    }
    const bool isExplosiveKind=(item.kind==ItemKind::Grenade||item.kind==ItemKind::Smoke||
                                item.kind==ItemKind::Rocket||item.kind==ItemKind::Launcher||
                                item.kind==ItemKind::Claymore||item.kind==ItemKind::Mine||item.kind==ItemKind::C4);
    if(item.kind==ItemKind::C4 && result.empty && handheld){
        auto det=s.explosives.detonateRemote(0);
        s.recentExplosions.insert(s.recentExplosions.end(),det.begin(),det.end());
    }
    if(result.shot && item.supplyBag()){
        s.throwBag(item,bf(hand),bf(muzzle),obf2::normalize({direction.x,direction.y,-direction.z}));
    }else if(result.shot && item.kind==ItemKind::Wrench){
        const obf2::Vec3f origin=bf(muzzle);
        for(const auto& asset:s.assets){
            if(obf2::length(asset.position-origin)<=4.0f){
                auto it=s.vehicleCombat.find(asset.spawner);
                if(it!=s.vehicleCombat.end() && it->second.repair(25.f))break;
            }
        }
    }else if(result.shot && item.kind==ItemKind::Knife){
        const obf2::Vec3f origin=bf(muzzle);
        const obf2::Vec3f aim=obf2::normalize({direction.x,direction.y,-direction.z});
        const obf2::Vec3f tip=origin+aim*2.2f;
        auto wall=s.trace(origin,tip);
        auto actor=s.encounter.trace(origin,tip,wall.hit?wall.fraction:1.00001f);
        if(actor.index>=0 && s.encounter.enemies()[actor.index].team!=s.playerTeam){
            s.encounter.damage(actor.index,std::max(item.damage,100.f));
        }
    }else if(result.shot && isExplosiveKind){
        const obf2::Vec3f aim=obf2::normalize({direction.x,direction.y,-direction.z});
        s.explosives.spawn(item,s.playerTeam,0,bf(muzzle),aim,s.physics.gravity);
        result.gunProjectileCreated=(item.kind==ItemKind::Rocket||item.kind==ItemKind::Launcher);
    }else if((result.shot && !paddles) || discharge){
        // Stop an obstructed muzzle at the first surface instead of spawning
        // the projectile on the far side of a wall the barrel passed through.
        auto obstruction=s.trace(bf(hand),bf(muzzle));
        if(obstruction.hit){
            impact(obstruction);
            if(obstruction.material>=0)result.impacts.push_back({obstruction.point,item.projectileMaterial,obstruction.material});
        }
        else {
            const auto aim=obf2::normalize({direction.x,direction.y,-direction.z});
            for(int pellet=0;pellet<item.pellets;++pellet){
                auto ray=item.pellets>1?shotDirection(aim,item.pelletDeviation,s.shotRandom):aim;
                s.bullets.push_back({bf(muzzle),ray*item.velocity,item.lifetime,item.damage,discharge?item.reviveHealth:0.f,
                    item.falloff,0,item.tracer.visible(s.weapon().shots)?&item.tracer:nullptr,item.projectileMaterial});
            }
            result.gunProjectileCreated=item.kind==ItemKind::Gun||item.kind==ItemKind::Rocket||item.kind==ItemKind::Launcher;
        }
    }
    for(auto& b:s.bullets){
        const float step=std::min(b.life,elapsed);const auto end=b.position+b.velocity*step;
        // Straight trajectory for this milestone. Projectile gravity/drag,
        // deviation, penetration and ricochet are listed as unported debt.
        auto hit=s.trace(b.position,end);
        const float wall=hit.hit?hit.fraction:1.00001f;
        auto actor=b.restoreHealth>0?s.encounter.tracePaddles(b.position,end,wall):s.encounter.trace(b.position,end,wall);
        if(actor.index>=0){
            hit.hit=true;hit.point=actor.point;hit.fraction=actor.fraction;hit.normal=obf2::normalize(b.velocity)*-1.f;
            if(actor.material>=0)result.impacts.push_back({actor.point,b.material,actor.material,true});
            const auto& target=s.encounter.enemies()[actor.index];
            if(b.restoreHealth>0 && target.health<=0)
                s.encounter.reviveBot(size_t(actor.index),0,b.restoreHealth);
            else if(target.team!=s.playerTeam){
                float damage=b.falloff.at(b.damage,b.distance+obf2::length(hit.point-b.position));
                damage*=s.soldierMaterials.multiplier(b.material,actor.material);
                s.encounter.damage(actor.index,damage);
                WORLD_LOG("ENEMY HIT id=%d health=%.1f damage=%.1f kills=%u",actor.index,s.encounter.enemies()[actor.index].health,damage,s.encounter.kills());
            }
        }
        else if(hit.hit && hit.material>=0)result.impacts.push_back({hit.point,b.material,hit.material});
        if(b.tracer || !s.round.running())
            s.visuals.push_back({xr(b.position),xr(hit.point),{},.055f,false,false,b.tracer});
        b.distance+=obf2::length(hit.point-b.position);b.position=hit.point;b.life-=step;
        if(hit.hit){impact(hit);b.life=0;}
    }
    std::erase_if(s.bullets,[](const auto& b){return b.life<=0;});
    // Advance ballistic explosives, proximity mines, and vehicle combat timers.
    s.recentExplosions.clear();
    std::vector<refractor::ExplosiveWorld::ProximityTarget> proxTargets;
    for(const auto& e:s.encounter.enemies()){
        if(e.health>0)proxTargets.push_back({e.feet+obf2::Vec3f{0,0.9f,0},e.team,false});
    }
    for(const auto& asset:s.assets){
        const auto it=s.vehicleCombat.find(asset.spawner);
        if(it!=s.vehicleCombat.end() && it->second.destroyed)continue;
        proxTargets.push_back({asset.position,asset.team,true});
    }
    auto traceFn=[&](obf2::Vec3f a,obf2::Vec3f b){return s.trace(a,b);};
    auto detonations=s.explosives.step(elapsed,traceFn,proxTargets);
    for(const auto& ev:detonations){
        s.recentExplosions.push_back(ev);
        for(size_t bi=0;bi<s.encounter.enemies().size();++bi){
            const auto& e=s.encounter.enemies()[bi];
            if(e.health<=0 || e.team==ev.ownerTeam)continue;
            const float dmg=refractor::ExplosiveWorld::splashDamageAt(ev,e.feet+obf2::Vec3f{0,0.9f,0},traceFn);
            if(dmg>0.f)s.encounter.damage(int(bi),dmg);
        }
        for(size_t ai=0;ai<s.assets.size();++ai){
            auto it=s.vehicleCombat.find(s.assets[ai].spawner);
            if(it==s.vehicleCombat.end()||it->second.destroyed)continue;
            const float dmg=refractor::ExplosiveWorld::splashDamageAt(ev,s.assets[ai].position,traceFn);
            if(dmg>0.f || (ev.emp && obf2::length(s.assets[ai].position-ev.position)<ev.radius)){
                const bool killed=it->second.applyDamage(dmg,ev.emp);
                if(killed && s.occupiedVehicle && *s.occupiedVehicle==ai){
                    s.occupiedVehicle.reset();
                    s.encounter.hurtPlayer(100.f,0,s.body.position);
                }
            }
        }
        if(s.playerDeployed && s.encounter.alive()){
            const float selfDmg=refractor::ExplosiveWorld::splashDamageAt(ev,s.body.position+obf2::Vec3f{0,0.9f,0},traceFn);
            if(selfDmg>0.f)s.encounter.hurtPlayer(selfDmg,0,s.body.position);
        }
    }
    for(auto& [spawner,vc]:s.vehicleCombat){
        if(vc.tick(elapsed)){
            for(auto& asset:s.assets){
                if(asset.spawner==spawner){asset.position=vc.spawnPosition;asset.rotation=vc.spawnRotation;++s.assetRevision;break;}
            }
        }
    }
    // Limit transient feedback only; this does not limit shots or collision.
    if(s.visuals.size()>128)s.visuals.erase(s.visuals.begin(),s.visuals.end()-128);
    if(result.shot){
        const int mode=s.weapon().definition.fireModes[s.weapon().fireMode%s.weapon().definition.fireModes.size()];
        const char* modeName=mode==2?"auto":mode==1?"burst":"single";
        WORLD_LOG("SHOT mode=%s ammo=%d muzzle=%.2f/%.2f/%.2f",modeName,s.weapon().ammo,muzzle.x,muzzle.y,muzzle.z);
    }
    if(result.reloadStarted)WORLD_LOG("RELOAD started seconds=%.3f ammo=%d",s.weapon().definition.reloadSeconds,s.weapon().ammo);
    if(result.reloadFinished)WORLD_LOG("RELOAD complete ammo=%d spare=%d",s.weapon().ammo,s.weapon().spareMagazines);
    return result;
}

const Encounter& Bf2World::encounter()const{return state_->encounter;}
ProjectileHit Bf2World::traceProjectile(obf2::Vec3f from,obf2::Vec3f to)const{return state_->trace(from,to);}
const CaptureObjective& Bf2World::objective()const{return state_->objective;}
OriginalHud& Bf2World::originalHud(){state_->syncMovingMarkers();return state_->hud;}
void Bf2World::updateHud(float elapsed,WorldPoint head,float yaw){
    state_->syncMovingMarkers();
    auto& s=*state_;
    float charge=s.equipment.armed()&&(s.weapon().definition.supplyBag() || s.weapon().definition.kind==ItemKind::Defibrillator)?s.abilityCharge:-1.f;
    s.hud.update(elapsed,{head.x+s.origin.x,head.y+s.origin.y,-head.z+s.origin.z},yaw,
                 s.encounter,s.weapon(),s.sprint.stamina,s.objective,charge,s.round.running()?&s.round:nullptr,s.playerDeployed,s.equipment.armed());
}
WorldPoint Bf2World::toRender(obf2::Vec3f p)const{auto o=state_->origin;return {p.x-o.x,p.y-o.y,-(p.z-o.z)};}
obf2::Vec3f Bf2World::toGame(WorldPoint p)const{auto o=state_->origin;return {p.x+o.x,p.y+o.y,-p.z+o.z};}
const HelicopterSoundBank& Bf2World::helicopterSounds()const{return state_->helicopterAudio;}
const FixedWingSoundBank& Bf2World::fixedWingSounds()const{return state_->fixedWingAudio;}
const VehicleCabinBank& Bf2World::vehicleCabin()const{return state_->cabin;}
const VehicleHornBank& Bf2World::vehicleHorns()const{return state_->horns;}
std::size_t Bf2World::spawnerCount()const{return state_->gameplay.spawners.size();}
std::optional<CarEngineSoundPose> Bf2World::occupiedCarSoundPose()const{
    return state_->occupiedVehicle ? carSoundPose(*state_->occupiedVehicle) : std::nullopt;
}
std::optional<CarEngineSoundPose> Bf2World::carSoundPose(std::size_t assetIndex)const{
    const auto& s=*state_;
    if(assetIndex>=s.assets.size())return {};
    const auto& asset=s.assets[assetIndex];
    const auto car=s.cars.find(asset.spawner);
    const auto recording=s.carRecordings.find(asset.templateName);
    if(car==s.cars.end() || recording==s.carRecordings.end() || !recording->second)return {};
    const auto& body=car->second.chassis.body;
    return CarEngineSoundPose{&*recording->second,obf2::translation(body.position)*body.orientation};
}
const MapAmbience& Bf2World::mapAmbience()const{return state_->ambient;}
std::string Bf2World::armyName(int team)const{
    if(team!=1 && team!=2)throw std::out_of_range("Unknown soldier team");
    return obf2::normalizeAssetPath(state_->level.teamNames[team]);
}
unsigned Bf2World::controlPointFlag(int team)const{return state_->flagModels.at(team);}
const SoldierLighting& Bf2World::soldierLighting()const{return state_->soldierLighting;}
const SoundPropagation& Bf2World::soundPropagation()const{return state_->soundSettings;}
void Bf2World::preparePractice(){
    auto& s=*state_;
    if(s.practicePrepared)return;
    // Find three grounded, unobstructed stations in the visible scene. Check
    // the full standing volume and sight line, not only the terrain height.
    std::vector<obf2::Vec3f> stations;
    for(float distance:{18.f,26.f,34.f,42.f,50.f,60.f}){
        for(float degrees:{0.f,-10.f,10.f,-20.f,20.f,-35.f,35.f,-50.f,50.f,-75.f,75.f}){
            const float a=degrees*.01745329252f;
            obf2::Vec3f p{s.origin.x+std::sin(a)*distance,0,s.origin.z+std::cos(a)*distance};
            auto ground=s.level.groundContactAt(p);p.y=ground.height;
            if(ground.normal.y<.95f||std::abs(p.y-s.origin.y)>4.f)continue;
            bool valid=!s.trace(s.origin+obf2::Vec3f{0,1.5f,0},p+obf2::Vec3f{0,1.2f,0}).hit;
            for(auto q:stations)if(obf2::length(p-q)<9.f)valid=false;
            for(float dx:{-.3f,0.f,.3f})for(float dz:{-.3f,0.f,.3f}){
                if(std::abs(s.level.groundContactAt(p+obf2::Vec3f{dx,0,dz}).height-p.y)>.18f)valid=false;
                if(s.trace(p+obf2::Vec3f{dx,.08f,dz},p+obf2::Vec3f{dx,1.9f,dz}).hit)valid=false;
            }
            for(float y:{.3f,1.f,1.7f})for(auto offset:{obf2::Vec3f{.35f,0,0},obf2::Vec3f{0,0,.35f}})
                if(s.trace(p+obf2::Vec3f{0,y,0}-offset,p+obf2::Vec3f{0,y,0}+offset).hit)valid=false;
            if(valid){stations.push_back(p);WORLD_LOG("ENCOUNTER station=%zu bf2=%.3f/%.3f/%.3f distance=%.1f",stations.size(),p.x,p.y,p.z,distance);}
            if(stations.size()==3)break;
        }
        if(stations.size()==3)break;
    }
    if(stations.size()!=3)throw std::runtime_error("Could not validate three safe encounter stations");
    s.navigation.build(s.origin,66,1.5f,[&s](auto p,auto& result){return s.groundForEnemy(p,result);},[&s](auto a,auto b){return s.enemyPassage(a,b);});
    if(s.navigation.validCount()<100)throw std::runtime_error("Insufficient validated navigation space");
    for(auto p:stations)if(s.navigation.route(p,s.origin).empty())throw std::runtime_error("Enemy station has no clear route to start");
    WORLD_LOG("NAVIGATION ready walkableNodes=%zu spacing=1.5 extent=66",s.navigation.validCount());
    s.encounter.configure(stations,100,15,3);
    s.encounter.navigation([&s](auto a,auto b){return s.navigation.route(a,b);},[&s](auto a,auto b,auto& result){return s.navigation.step(a,b,result);},[&s](auto player,unsigned count,unsigned wave){return s.navigation.spawnSites(player,count,wave);});
    s.practicePrepared=true;
}
void Bf2World::startEncounter(){preparePractice();reset();state_->encounter.start();state_->weapon().cancelInput();WORLD_LOG("ENCOUNTER starting in 3 seconds");}
EncounterFrame Bf2World::advanceEncounter(float elapsed,WorldPoint head,std::optional<float> bodyYaw){
    if(!std::isfinite(elapsed) || elapsed<=0)return {};
    if(bodyYaw && std::isfinite(*bodyYaw))state_->localPose.yaw=*bodyYaw;
    if(!state_->round.running() || elapsed<=.05f){
        auto result=stepEncounter(elapsed,head);
        state_->supplyHand.reset();
        return result;
    }
    EncounterFrame result;
    while(elapsed>0 && !state_->round.winner()){
        const float step=std::min(elapsed,.05f);
        const auto before=deploymentSerial();
        auto frame=stepEncounter(step,head);
        if(before!=deploymentSerial()){
            head=renderedFeet();
            head.y+=standingTrackingHeight;
        }
        result.shots.insert(result.shots.end(),frame.shots.begin(),frame.shots.end());
        result.weaponCues.insert(result.weaponCues.end(),frame.weaponCues.begin(),frame.weaponCues.end());
        result.impacts.insert(result.impacts.end(),frame.impacts.begin(),frame.impacts.end());
        result.voices.insert(result.voices.end(),frame.voices.begin(),frame.voices.end());
        result.died|=frame.died;
        result.playerHit|=frame.playerHit;
        result.revived|=frame.revived;
        elapsed-=step;
    }
    // One tracked hand sample covers the entire display frame, including
    // every simulation substep when a frame is late.
    state_->supplyHand.reset();
    return result;
}
EncounterFrame Bf2World::stepEncounter(float dt,WorldPoint head){
    auto& s=*state_;
    // Track actual room-scale/crouched head placement for incoming fire, while
    // the movement body remains owned by the original collision controller.
    obf2::Vec3f feet{head.x+s.origin.x,s.body.position.y,-head.z+s.origin.z};
    if(!(dt>0) || !std::isfinite(dt) || (s.round.running()&&s.round.winner()))return {};
    dt=std::min(dt,.05f);
    auto clear=[&](auto a,auto b){return !s.trace(a,b).hit;};
    const float height=std::clamp(head.y+s.origin.y-feet.y,s.round.running()?0.f:.7f,2.f);
    EncounterFrame frame;
    if(s.round.running()){
        auto goal=[&](const Enemy& actor){
            // Prefer the closest capturable enemy point. Defend the nearest flag when all are ours.
            const CaptureObjective* best=nullptr;float score=std::numeric_limits<float>::max();
            for(const auto& cp:s.round.flags()){
                if(cp.definition().unableToChangeTeam)continue;
                float d=obf2::length(cp.definition().position-actor.feet)+(cp.owner()==actor.team?10000.f:0.f);
                if(d<score){score=d;best=&cp;}
            }
            if(!best){
                if(!s.round.flags().empty())best=&s.round.flags().front();
                else return std::pair{0,actor.feet};
            }
            const auto& def=best->definition();
            return std::pair{def.id,best->inside(actor.feet)?actor.feet:def.position};
        };
        const auto& paddles=s.equipment.definition("defibrillator");
        s.botBodies.resize(s.encounter.enemies().size());
        s.botClocks.resize(s.botBodies.size());
        for(size_t i=0;i<s.botBodies.size();++i)
            if(s.encounter.enemies()[i].health<=0)s.botBodies[i]={};
        const BotGroundMotion grounding{s.round.settings().navRadius,s.round.settings().navAllowedHeightDiff,[&](size_t index,Enemy& actor,float elapsed){
            auto& walk=s.botBodies[index];
            auto& clock=s.botClocks[index];
            if(walk.life!=actor.lifeId)clock={};
            const auto& physics=s.botPhysics[actor.team][actor.kit];
            const auto& soldier=s.level.kitSoldiers[actor.team][actor.kit];
            walk.advance(actor,elapsed,physics,s.level,*s.collision,[&](const BotGroundBody& motion){
                auto surface=motion.body.lastAudioSurface;
                if(surface.source==obf2::server::SoldierAudioSurface::Source::Terrain)
                    surface.material=s.driveTerrain.at(surface.position);
                auto cue=s.footsteps.tickBot(clock,soldier,motion.body.position,motion.soundVelocity,actor.yaw,
                    motion.swim.swimming?3u:unsigned(actor.pose),motion.body.onGround,surface.material,obf2::server::kTickTime,physics.runSpeed);
                if(cue)s.pendingBotFootsteps.push_back({*cue,index,actor.lifeId,motion.ticks});
            });
        }};
        const bool revived=s.encounter.advanceMedics(dt,s.fallenPlayer,s.round.reviveTimeLeft(),
            s.round.settings().manDownSeconds,paddles,s.equipment.kits()[5].abilityRestoreRate,s.physics.runSpeed,
            clear,[&](auto from,auto to,float maxLength){return s.roundNav.routeTo(from,to,maxLength);},&grounding);
        if(revived){
            s.round.playerRevived();
            s.spawnRequest.reset();
            s.weapon().cancelInput();
        }
        s.localPose.age+=dt;
        frame=s.encounter.advanceConquest(dt,feet,height,s.playerDeployed&&s.encounter.alive(),clear,
            [&](auto from,auto to){return s.roundNav.route(from,to);},
            s.physics.runSpeed,goal,[&](auto a,auto b){auto hit=s.trace(a,b);return MaterialContact{hit.hit?hit.fraction:2.f,hit.material};},s.localPose,&grounding);
        frame.revived=revived;
        frame.voices=s.encounter.takeVoices();
        for(auto& voice:frame.voices)if(voice.local)voice.kit=int(s.equipment.selectedKit());
        if(frame.died){
            s.occupiedVehicle.reset();
            s.fallenPlayer=feet;s.pendingPaddles.reset();
            s.round.playerDown();
            if(s.lastChoice && s.round.owner(s.lastChoice->point)==s.lastChoice->team)s.spawnRequest=s.lastChoice;
        }
        for(size_t i=0;i<s.encounter.enemies().size();i++){
            const auto& actor=s.encounter.enemies()[i];
            if(actor.health>0)continue;
            if(!actor.deathCharged && actor.deadTime>=s.round.settings().manDownSeconds){
                s.round.death(actor.team);s.encounter.accountDeath(i);
            }
            if(!s.round.winner() && actor.deathCharged && s.round.owned(actor.team)>0 && actor.deadTime>=s.round.settings().spawnSeconds)
                if(auto site=s.nextBotSite(actor.team,s.encounter.enemies()))s.encounter.respawnActor(i,*site);
        }
        auto& scores=s.encounter.scores();
        for(const auto& event:s.encounter.takeDownEvents()){
            const int side=scores.standings()[event.attacker].team;
            if(scores.standings()[event.victim].team==side)continue;
            for(const auto& cp:s.round.flags()){
                const auto& def=cp.definition();
                if(cp.owner()==side && !def.unableToChangeTeam && !def.onlyTakeableByTeam && cp.inside(event.feet)){
                    scores.defend(event.attacker);
                    break;
                }
            }
        }
        s.round.advance(dt,feet,s.playerDeployed&&s.encounter.alive(),s.encounter.enemies(),&scores);
        if(!s.emptySpawners.empty() && !s.round.winner())s.spawnAvailableAssets(dt);
        if(s.spawnRequest && (s.round.winner() || s.round.owner(s.spawnRequest->point)!=s.spawnRequest->team))
            s.spawnRequest.reset();
        if(s.spawnRequest && s.round.spawnSecondsLeft()==0){
            auto choice=*s.spawnRequest;s.spawnRequest.reset();std::string reason;deploy(choice,reason);
        }
    }else frame=s.encounter.advance(dt,feet,height,clear);
    s.advanceBags(dt,feet,std::clamp(head.y+s.origin.y-feet.y,.7f,2.f));
    auto phase=s.encounter.phase();
    if(!s.round.running() && (phase==EncounterPhase::Fighting||phase==EncounterPhase::Intermission||phase==EncounterPhase::Secure)){s.objective.advance(dt,feet,s.encounter.alive(),s.encounter.enemies());if(s.objective.captured())s.encounter.objectiveCaptured();}
    if(frame.waveStarted){s.equipment.reset();s.weapon().cancelInput();s.bullets.clear();s.visuals.clear();s.lights.clear();WORLD_LOG("WAVE %u resupply health=100 ammo=%d",s.encounter.wave(),s.weapon().ammo);}
    if(s.round.running()){
        std::erase_if(s.lights,[&](auto& v){v.life-=dt;return v.life<=0;});
        std::erase_if(s.visuals,[&](auto& v){if(v.tracer)return v.enemy;v.life-=dt;return v.life<=0;});
    }
    for(const auto& shot:frame.shots){
        frame.weaponCues.push_back({BotWeaponSound::Fire,shot.team,shot.kit,shot.weaponSlot,shot.from});
        s.flash(toRender(shot.from),s.kitWeapons[shot.team][shot.kit][shot.weaponSlot].muzzleLight);
        if(!s.round.running()){
            auto hit=s.trace(shot.from,shot.to);
            s.visuals.push_back({toRender(shot.from),toRender(hit.point),{},.12f,false,true});
        }
    }
    for(const auto& path:frame.tracers)
        s.visuals.push_back({toRender(path.from),toRender(path.to),{},dt,false,true,&s.kitWeapons[path.team][path.kit][path.slot].tracer});
    if(frame.died){s.bullets.clear();s.weapon().cancelInput();WORLD_LOG("ENCOUNTER player down; original deployment opens for respawn");}
    return frame;
}
#if !defined(__ANDROID__) || defined(BF2_ROUND_CHECK_STDOUT)
std::optional<Bf2World::BotGroundCheck> Bf2World::botGroundForChecks(size_t index)const{
    const auto& s=*state_;
    if(index>=s.botBodies.size())return std::nullopt;
    const auto& actor=s.encounter.enemies().at(index);
    const auto& walk=s.botBodies[index];
    if(actor.health<=0 || walk.life!=actor.lifeId)return std::nullopt;
    auto last=walk.body.lastAudioSurface;
    bool staticMatch=false;
    using Source=obf2::server::SoldierAudioSurface::Source;
    if(last.source==Source::Terrain)last.material=s.driveTerrain.at(last.position);
    if(last.source==Source::StaticObject){
        // Independently re-query the original static triangles at the reported contact.
        std::vector<obf2::server::MeshContact> near;
        s.collision->sphereContacts(last.position,{},.02f,near);
        for(const auto& face:near)
            if(face.staticSurface && face.surfaceMaterial==last.material)staticMatch=true;
    }
    return BotGroundCheck{last,walk.ticks,walk.body.onGround,walk.swim.swimming,staticMatch,
                          s.level.groundContactAt(walk.body.position).height,walk.soundVelocity,s.level.kitSoldiers[actor.team][actor.kit]};
}
bool Bf2World::swimmingMotionForChecks(obf2::Vec3f& position,obf2::Vec3f& velocity,std::string& soldier)const{
    const auto& s=*state_;
    position=s.body.position;
    velocity=(position-s.previous)*(1.f/obf2::server::kTickTime);
    soldier=s.localSoldierName;
    return s.swim.swimming;
}
std::pair<bool,bool> Bf2World::localGaitFlagsForChecks()const{
    return {state_->body.onGround && !state_->swim.swimming,state_->sprint.sprinting};
}

std::size_t Bf2World::boardGroundCarForChecks(std::string_view model,std::string_view spawner,int captureTeam){
    auto& s=*state_;
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    beginRound();
    std::string reason;
    float heading=0;
    for(const auto& flag:s.round.flags())if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
    require(s.playerDeployed,"Ground driving requires a live deployment");
    const auto level=obf2::normalizeAssetPath(s.level.name);
    int capturePoint=level=="dalian_plant" && model=="usjep_hmmwv"?503:
        level=="dragon_valley" && model=="jeep_faav"?702:0;
    int team=2;
    if(!spawner.empty()){
        const auto& sites=s.gameplay.spawners;
        const auto site=std::find_if(sites.begin(),sites.end(),[&](const auto& item){return obf2::normalizeAssetPath(item.templateName)==spawner;});
        require(site!=sites.end(),"Requested vehicle pad does not exist in original map");
        if(captureTeam){
            require(captureTeam==1 || captureTeam==2,"Invalid capture team");
            require(site->templateByTeam.count(captureTeam) && obf2::normalizeAssetPath(site->templateByTeam.at(captureTeam))==model,
                    "Original spawner does not issue that vehicle to the requested team");
            team=captureTeam;capturePoint=site->controlPointId;
        }
    }
    if(capturePoint && s.round.owner(capturePoint)!=team){
        const auto point=std::find_if(s.round.flags().begin(),s.round.flags().end(),[capturePoint](const auto& flag){return flag.definition().id==capturePoint;});
        require(point!=s.round.flags().end(),"Requested vehicle control point is absent");
        std::vector<Enemy> capturers;
        if(team==1){
            Enemy bot{};
            bot.team=1;
            bot.feet=point->definition().position;
            capturers.push_back(bot);
        } else s.body.position=point->definition().position;
        for(int tick=0;tick<1800 && point->owner()!=team;++tick)
            s.round.advance(1.f/30.f,s.body.position,team==2,capturers);
        require(point->owner()==team,"Authored control point did not change ownership");
        advanceEncounter(1.f/30.f,renderedFeet());
    }
    for(size_t i=0;i<s.assets.size();++i){
        const auto& asset=s.assets[i];
        if(asset.templateName!=model || (!spawner.empty() && obf2::normalizeAssetPath(s.gameplay.spawners.at(asset.spawner).templateName)!=spawner))continue;

        require(asset.driver&&!asset.driver->entries.empty(),"Ground vehicle missing driver entry");
        s.body.position=obf2::transformPoint(asset.transform()*asset.driver->entries.front().pose,{});
        equipment().stow();
        require(vehicleUseFromB(true,inVehicle(),false,equipment().armed(),false),"Empty-handed B did not request entry");
        require(useVehicle(heading)&&s.occupiedVehicle==i,"Could not board the original ground vehicle");
        return i;
    }
    throw std::runtime_error("Test map has no requested driveable ground vehicle");
}

void Bf2World::runLightBuggyChecks(bool us){
    const auto index=boardGroundCarForChecks(us?"jeep_faav":"jep_mec_paratrooper");
    const auto& s=*state_;
    const auto& vehicle=s.cars.at(s.assets[index].spawner);
    const auto& body=vehicle.chassis.body;
    auto require=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    const auto& gearbox=vehicle.spec.gearbox;
    require(vehicle.spec.mass==1000 && gearbox.forwardGears==5 && vehicle.spec.hullMaterials.size()==(us?22:16),
            "Light buggy body or five-speed gearbox differs from PC");
    require(gearbox.maximumRpm==(us?4000:3750) && gearbox.authoredRatios.back()==(us?.74f:.8f),
            "Light buggy has the wrong engine or final gear");
    require(vehicle.spec.tire.engineTorque==300 && vehicle.spec.tire.differential==2 && vehicle.spec.tire.wheelInertia==25,
            "Light buggy engine constants differ from PC");
    for(auto material:vehicle.spec.hullMaterials)require(material==26,"Light buggy armour material differs from PC");
    for(size_t i=0;i<vehicle.spec.wheels.size();++i){
        const auto& wheel=vehicle.spec.wheels[i];
        const auto strength=us?(i<2?30:25):(i<2?32:28);
        const bool front=obf2::transformPoint(wheel.mount,{}).z>0.f;
        require(wheel.grip==(front?FreeRolling:Driven),"Light buggy axle grip differs from PC");
        require(wheel.material==22 && wheel.strength==strength,"Light buggy tyre material or spring rate differs from PC");
    }
    // Matching SP16 spawn after 90 parked ticks and 29 forward ticks at 30 Hz.
    struct Sample {const char* map; bool us; obf2::Vec3f position,angles; float speed,parkedSpeed;};
    static const Sample samples[]={
        {"dragon_valley", true, {-207.9879302979f, 92.9655685425f, -434.8204345703f}, {85.5217465158f, 1.2084856029f, 0.1314892058f}, 9.5548403591f, 0.0124948625f},
        {"dalian_plant", true, {-140.0310058594f, 153.8261871338f, -53.3339347839f}, {-179.1125284829f, 0.5238931081f, 0.1239429811f}, 9.5997343733f, 0.0006212639f},
        {"songhua_stalemate", true, {118.3794555664f, 173.0392456055f, -136.9932098389f}, {-89.4927430791f, 0.5481718114f, 0.1186969888f}, 9.7761185805f, 0.0360113100f},
        {"operationharvest", true, {216.21098328f, 30.45509529f, 69.34648132f}, {90.88315937f, 0.51371576f, 0.13255451f}, 9.64396926f, 0.00060962f},
        {"operationroadrage", true, {172.70979309f, 56.58174133f, -185.65292358f}, {-0.54077720f, 0.48847431f, 4.15494838f}, 9.37832359f, 0.05272833f},
        {"road_to_jalalabad", true, {153.54852295f, 38.24749756f, -159.87368774f}, {89.94583463f, 0.42842595f, -0.00841191f}, 9.56876284f, 0.00060810f},
        {"zatar_wetlands", true, {-361.36746216f, 35.64513016f, -267.49786377f}, {-178.97951428f, 0.52482355f, 0.14039377f}, 9.58447232f, 0.00060032f},
        {"operation_clean_sweep", false, {-533.15734863f, 37.24243546f, -0.78645319f}, {136.26042444f, -1.63859022f, -0.29116660f}, 9.77376969f, 0.03626180f},
        {"operationharvest", false, {460.20175171f, 30.43224525f, 418.93698120f}, {-152.73913915f, -6.13852096f, 0.24860314f}, 8.54695743f, 0.10476262f},
        {"operationroadrage", false, {-170.45315552f, 48.68152618f, -148.64309692f}, {90.16431145f, -1.33062328f, -0.57209305f}, 9.63849681f, 0.00392487f},
        {"road_to_jalalabad", false, {281.44326782f, 48.60543823f, 39.49778748f}, {-90.00547061f, -1.25257931f, 0.01068184f}, 9.66109288f, 0.00026375f},
        {"zatar_wetlands", false, {279.17535400f, 36.54163361f, -388.95178223f}, {-43.09497548f, -1.25474916f, 0.01082580f}, 9.61986554f, 0.00028891f},
    };
    const auto level=obf2::normalizeAssetPath(s.level.name);
    const auto sample=std::find_if(std::begin(samples),std::end(samples),[&](const auto& row){
        return row.map==level && row.us==us;
    });
    require(sample!=std::end(samples),"Missing original buggy driving sample");
    auto run=[&](int count,float steering,float pedal){
        for(int i=0;i<count;++i)advanceGroundDrive(1.f/30,steering,pedal,false);
    };
    run(90,0,0);
    require(std::abs(obf2::length(body.velocity)-sample->parkedSpeed)<.001f,"Parked buggy motion differs from PC");
    run(29,0,1);
    require(obf2::length(body.position-sample->position)<.00025f,"Buggy starting position differs from PC");
    const auto rotation=obf2::rotationYawPitchRoll(sample->angles.x,sample->angles.y,sample->angles.z);
    for(size_t i=0;i<16;++i)
        require(std::abs(body.orientation.m[i]-rotation.m[i])<.00008f,"Buggy starting orientation differs from PC");
    require(std::abs(obf2::length(body.velocity)-sample->speed)<.001f && vehicle.chassis.engine.gear==1,
            "Buggy starting speed or gear differs from PC");
    run(46,0,1);
    run(45,.5f,.8f);
    run(30,-1,0);
    run(75,0,-1);
    run(30,0,0);
    WORLD_LOG("GroundDrive verified %s at %s through 345 ticks",s.assets[index].templateName.c_str(),sample->map);
}

void Bf2World::runBoatDriveChecks(std::string_view spawner,int captureTeam){
    auto& s=*state_;
    const auto index=boardGroundCarForChecks("boat_rib",spawner,captureTeam);
    const auto& asset=s.assets[index];
    auto& boat=s.boats.at(asset.spawner);
    if(!asset.driver || asset.driver->passengers.size()!=5 || !selectVehicleSeat(1))throw std::runtime_error("RIB seat layout differs");
    std::printf("RIBSPAWN %s %.9g %.9g %.9g\n",s.gameplay.spawners.at(asset.spawner).templateName.c_str(),
        asset.position.x,asset.position.y,asset.position.z);
    const float yaw[]={0,0,0,.5f,.5f,-.65f,-.65f,0,0},throttle[]={0,0,.5f,.75f,1,.6f,0,-.5f,0};
    for(unsigned i=0;i<450;++i){
        if(i==90&&!selectVehicleSeat(0))throw std::runtime_error("Failed to board the RIB driver seat");
        advanceGroundDrive(1.f/30.f,yaw[i/50],throttle[i/50],false);
        auto pose=boat.chassis.body.orientation;
        const auto& b=boat.chassis.body;
        pose.m[12]=b.position.x;pose.m[13]=b.position.y;pose.m[14]=b.position.z;
        std::printf("RIB %u %.9g %.9g %.9g",i,boat.chassis.depth,boat.chassis.water.engine.rpm,boat.chassis.water.engine.load);
        for(auto v:pose.m)std::printf(" %.9g",v);
        std::printf(" %.9g %.9g %.9g %.9g %.9g %.9g %zu\n",b.velocity.x,b.velocity.y,b.velocity.z,
            b.angularVelocity.x,b.angularVelocity.y,b.angularVelocity.z,boat.bodyContacts.size());
        if(i==120 || i==180 || i==230 || i==330 || i==449){
            const auto& rig=*asset.driver;
            const auto found=jetSurfacePoses().find({asset.spawner,rig.wheelPart});
            const auto exterior=found==jetSurfacePoses().end()?rig.wheel:found->second*rig.wheel;
            std::printf("RIBWHEEL %u %.9g",i,asset.steeringWheelDegrees);
            for(const auto& transform:{exterior,rig.handInHull(0,asset.steeringWheelDegrees),rig.handInHull(1,asset.steeringWheelDegrees)})
                for(float v:transform.m)std::printf(" %.9g",v);
            std::printf("\n");
        }
        if(i==230 || i==330 || i==449){
            for(int seat=0;seat<=int(asset.driver->passengers.size());++seat){
                if(!selectVehicleSeat(seat))throw std::runtime_error("Missing RIB crew seat");
                const auto cam=obf2::translation(s.origin)*vehicleCamera();
                const auto& role=seat?asset.driver->passengers[seat-1].name:asset.templateName;
                std::printf("RIBSEAT %u %d %s",i,seat,role.c_str());
                for(float v:cam.m)std::printf(" %.9g",v);
                std::putchar('\n');
            }
            if(!selectVehicleSeat(0))throw std::runtime_error("RIB driver selection lost");
        }
    }
}
void Bf2World::runVodnikDriveChecks(){
    const auto index=boardGroundCarForChecks("jep_vodnik");
    auto& s=*state_;
    const auto& vehicle=s.cars.at(s.assets[index].spawner);
    const auto& body=vehicle.chassis.body;
    auto require=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
    require(vehicle.spec.hullMaterials.size()==24 && vehicle.spec.wheels.size()==4,
            "Vodnik did not load its authored vehicle collision layer");
    for(size_t i=0;i<vehicle.spec.hullMaterials.size();++i)
        require(vehicle.spec.hullMaterials[i]==(i<12?26:102),"Vodnik armour/rubber vertex mapping is incorrect");
    for(const auto& wheel:vehicle.spec.wheels)require(wheel.material==102,"Vodnik tyre material is incorrect");
    require(vehicle.spec.tire.engineTorque==200 && vehicle.spec.tire.differential==5 &&
            vehicle.spec.tire.wheelInertia==200,"Vodnik drive settings differ from its stock template");
    float topSpeed=0;
    int frame=0;
    auto run=[&](int count,float steer,float throttle){
        for(int j=0;j<count;++j){
            ++frame;
            advanceGroundDrive(1.f/30,steer,throttle,false);
            topSpeed=std::max(topSpeed,obf2::length(body.velocity));
        }
    };
    run(90,0,0);
    require(obf2::length(body.velocity)<.5f,"Parked Vodnik failed to settle");
    run(29,0,1);
    // Pre-step 120 of the original 30 Hz PC simulation at the matching SP16 spawn.
    struct Reference {const char* map; obf2::Vec3f position, angles; float speed;};
    const Reference references[]={
        {"gulf_of_oman", {102.8011932f, 41.5386200f, 38.8211555f}, {179.5575047f, -1.2921782f, 0.0000014f}, 4.1705200f},
        {"operationroadrage", {-166.9605408f, 49.0667114f, -187.9008942f}, {-91.0025170f, -1.2920044f, 0.0000061f}, 4.1699878f},
        {"sharqi_peninsula", {-344.2193909f, 80.3365631f, -238.5378571f}, {89.1545009f, -1.2919093f, -0.0000067f}, 4.1695082f},
        {"strike_at_karkand", {-178.6653748f, 150.9375000f, 203.7969971f}, {-89.9994944f, -1.2902417f, -0.0000783f}, 4.1634983f},
    };
    const auto map=obf2::normalizeAssetPath(s.level.name);
    const auto sample=std::find_if(std::begin(references),std::end(references),
                                   [&](const auto& value){return value.map==map;});
    require(sample!=std::end(references),"Missing Vodnik spawn reference");
    require(obf2::length(body.position-sample->position)<.0003f,"Vodnik starting position differs from PC");
    const auto expected=obf2::rotationYawPitchRoll(sample->angles.x,sample->angles.y,sample->angles.z);
    for(size_t i=0;i<16;++i)require(std::abs(body.orientation.m[i]-expected.m[i])<.00003f,
                                    "Vodnik starting orientation differs from PC");
    require(std::abs(obf2::length(body.velocity)-sample->speed)<.003f && vehicle.chassis.engine.gear==1,
            "Vodnik starting speed or gear differs from PC");
    run(46,0,1);
    require(topSpeed>4,"Vodnik did not accelerate under its stock driver input");
    run(45,.5f,.8f);
    const auto& asset=s.assets[index];
    require(asset.driver && asset.driver->inputAxis==0 && asset.steeringWheelDegrees>10,
            "Vodnik cockpit wheel did not follow the positive yaw input");
    run(30,-1,0);
    const auto& rig=*asset.driver;
    require(std::abs(asset.steeringWheelDegrees+60.f)<.001f,"Vodnik cockpit missed its original negative yaw limit");
    const auto& moved=s.jetSurfacePoses.at({asset.spawner,rig.wheelPart});
    const auto rest=driverWheelGeometry(rig,0);
    const auto turned=driverWheelGeometry(rig,asset.steeringWheelDegrees);
    for(int h=0;h<2;++h){
        const auto& hand=rest.contact[h];
        const auto contact=obf2::transformPoint(moved,{hand.x,hand.y,hand.z});
        const auto& grip=turned.contact[h];
        require(obf2::length(contact-obf2::Vec3f{grip.x,grip.y,grip.z})<1e-5f,
                "Vodnik moving grip differs from the rendered wheel");
    }
    run(75,0,-1);
    run(30,0,0);
    require(frame==345 && body.position.y>s.level.groundContactAt(body.position).height,
            "Vodnik left the original ground on its drive route");

    boardGroundCarForChecks("jep_vodnik");
    for(int i=0;i<150;++i)advanceGroundDrive(1.f/30,0,i<90?0.f:1.f,false);
    require(occupiedGroundEngine()->signedRpm>.1f && obf2::length(*occupiedVehicleVelocity())>4.f,
            "Driver power handoff requires a moving vehicle");
    require(selectVehicleSeat(1),"Could not swap from the Vodnik driver's seat");
    advanceGroundDrive(1.f/30,0,1,false);
    const auto coast=occupiedGroundEngine().value();
    require(!coast.powered && !coast.inputActive && coast.signedRpm==0.f &&
            obf2::length(*occupiedVehicleVelocity())>1.f,
            "PC engine must switch off as the vehicle continues coasting");
    require(selectVehicleSeat(0),"Could not return to the Vodnik driver's seat");
    advanceGroundDrive(1.f/30,0,1,false);
    require(occupiedGroundEngine()->powered && occupiedGroundEngine()->inputActive,
            "Returning driver did not regain engine control");
    WORLD_LOG("Vodnik original driver/wheel/contacts passed on %s: %d ticks",s.level.name.c_str(),frame);
}

void Bf2World::runGroundDriveChecks(GroundDriveObserver observer,void* context){
    auto& s=*state_;
    auto require=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    const auto i=boardHumveeForChecks();
    const auto& asset=s.assets[i];
    const auto& car=s.cars.at(asset.spawner);
    auto run=[&](int n,float yaw,float throttle,bool suppress){
        for(int j=0;j<n;++j){
            advanceGroundDrive(1.f/30.f,yaw,throttle,suppress,observer,context);
            auto v=occupiedVehicleVelocity(); auto engine=occupiedGroundEngine();
            require(v && engine && std::isfinite(v->x+v->y+v->z),"Invalid HMMWV runtime state");
            if(j==0 || (j+1)%15==0)WORLD_LOG("DRIVESTATE %d %.2f %.2f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %d %.6f %.6f %.6f %.6f",
                j,yaw,throttle,asset.position.x,asset.position.y,asset.position.z,asset.rotation.x,asset.rotation.y,asset.rotation.z,
                v->x,v->y,v->z,engine->gear,engine->signedRpm,engine->clutch,car.chassis.steering[0],car.chassis.spin[0]);
        }
    };
    std::vector<double> timestamps;
    auto observe=[](void* context,const GroundDriveAudioTick& event){
        static_cast<std::vector<double>*>(context)->push_back(event.simulationSeconds);
    };
    advanceGroundDrive(.1f,0,0,true,observe,&timestamps);
    advanceGroundDrive(1.f/120.f,0,0,true,observe,&timestamps);
    require(timestamps.size()==3,"A 100 ms frame must produce three engine-audio ticks");
    for(size_t index=0;index<timestamps.size();++index)
        require(std::abs(timestamps[index]-(index+1)/30.)<1.e-10,"Ground audio simulation timestamp drifted");
    run(90,0,1,true);
    auto start=asset.position;
    run(90,0,1,false);
    auto delta=asset.position-start;
    require(std::hypot(delta.x,delta.z)>1.f,"Stock drive did not move");
    const float initialHeading=asset.rotation.x;
    run(45,1,1,false);
    require(std::abs(asset.rotation.x-initialHeading)>1.f,"Steering failed to turn the HMMWV");
    require(std::abs(asset.steeringWheelDegrees+75.f)<.001f,"Humvee cockpit wheel missed its native right lock");
    const auto wheelKey=std::make_pair(asset.spawner,asset.driver->wheelPart);
    require(s.jetSurfacePoses.contains(wheelKey),"Turning the Humvee did not move its authored wheel part");
    const auto turned=driverWheelGeometry(*asset.driver,asset.steeringWheelDegrees);
    const auto rest=driverWheelGeometry(*asset.driver,0);
    for(int h=0;h<2;++h){
        const auto from=rest.contact[h];
        const auto placed=obf2::transformPoint(s.jetSurfacePoses.at(wheelKey),{from.x,from.y,from.z});
        require(obf2::length(placed-obf2::Vec3f{turned.contact[h].x,turned.contact[h].y,turned.contact[h].z})<.00001f,
                "Rendered steering wheel moved away from a PCVR hand contact");
    }
    auto grabAt=[&](const GroundDriverWheel& target){
        GroundDriverInput grips;
        std::array<GroundDriverHand,2> hands{};
        for(int h=0;h<2;++h)hands[h]={true,0,0,target.contact[h]};
        grips.sample(&turned,hands,int(i),1,true,true,false,0,0,false,false,1000);
        for(auto& hand:hands)hand.squeeze=1;
        return grips.sample(&turned,hands,int(i),1,true,true,false,0,0,false,false,1011).grabbed;
    };
    require(grabAt(turned)==std::array<bool,2>{true,true} && grabAt(rest)==std::array<bool,2>{false,false},
            "A regrip must follow the current left and right wheel contacts");
    run(90,-1,-1,false);
    run(60,0,0,false);
    require(selectVehicleSeat(1),"Failed to swap to passenger seat");
    run(5,0,1,false);
    require(!occupiedGroundEngine()->powered,"Passenger incorrectly powers ground drive");
    WORLD_LOG("GroundDrive normal round stock HMMWV displacement %.6f %.6f %.6f",delta.x,delta.y,delta.z);
    require(selectVehicleSeat(0),"Could not return to the Humvee driver's seat");
    GroundDriverInput controls;
    auto rim=driverWheelGeometry(*asset.driver,asset.steeringWheelDegrees);
    std::array<GroundDriverHand,2> hands{};
    for(int h=0;h<2;++h)hands[h]={true,0,0,rim.contact[h]};
    auto sample=[&](int frame){
        rim=driverWheelGeometry(*asset.driver,asset.steeringWheelDegrees);
        return controls.sample(&rim,hands,int(i),1,true,true,false,0,0,false,false,1+frame*11);
    };
    sample(0);
    hands[0].squeeze=hands[1].squeeze=.9f;
    const auto grab=sample(1);
    require(grab.grabbed[0]&&grab.grabbed[1],"Could not take both stock Humvee wheel grips");
    hands[1].trigger=.77f;
    const auto wheelStart=asset.position;
    for(int frame=2;frame<272;++frame){
        auto command=sample(frame);
        require(command.immersive&&std::abs(command.throttle-.75f)<1e-5f,"Incorrect immersive trigger pedal");
        advanceGroundDrive(1.f/90.f,command.steer,command.throttle,false,observer,context);
    }
    auto wheelDelta=asset.position-wheelStart;
    require(occupiedGroundEngine()->inputActive&&std::hypot(wheelDelta.x,wheelDelta.z)>1.f,"Physical pedals did not move the occupied Humvee");
    hands[0].trigger=.54f;
    const auto brake=sample(272);
    require(std::abs(brake.throttle+.5f)<1e-5f,"Brake failed to override a held accelerator");
    advanceGroundDrive(1.f/30.f,brake.steer,brake.throttle,false,observer,context);
    hands[0].squeeze=hands[1].squeeze=0;
    const auto released=sample(273);
    require(!released.steer&&!released.throttle,"Letting go retained physical driving input");
    WORLD_LOG("GroundDrive wheel both grips, trigger pedals, brake override and release passed; three-second displacement %.6f %.6f %.6f",wheelDelta.x,wheelDelta.y,wheelDelta.z);
    auto& vehicle=s.cars.at(asset.spawner);
    // Reuse the exact wall faces from the baseline driving routes. A nearby tree
    // can receive a legitimate impact without behaving like a flat wall.
    struct WallFixture { const char* map; obf2::Vec3f point, normal; int material; };
    static constexpr WallFixture walls[]={
        // Original Woodyard ch_wall_high_12m, vehicle collision face 4.
        {"dragon_valley",{-326.1828166619f, 60.1000000000f, -184.5065103896f},{0.8348478633f, 0.0000001589f, -0.5504807401f},78},
        // Dalian office_building, original vehicle collision face 34.
        {"dalian_plant",{90.97435421f,155.99456854f,-61.68060516f},{0.50000000f,0.00000000f,-0.86602540f},78},
        {"strike_at_karkand",{-133.4851f,162.2477f,-287.4983f},{0,0,-1},21},
        {"sharqi_peninsula",{-78.1117f,98.0463f,-100.1901f},{-.99970f,.02124f,.01188f},21},
        {"gulf_of_oman",{26.8798f,38.5498f,-300.0961f},{.06279f,0,-.99803f},78},
        {"operationroadrage",{249.7303f,56.1695f,-111.8718f},{-.99682f,0,-.07967f},20},
        // Original refinery fueltank_01, vehicle collision layer, face 9.
        {"daqing_oilfields",{-30.086837f,145.959294f,-185.205122f},{-1,0,0},21}
    };
    const auto map=obf2::normalizeAssetPath(s.level.name);
    auto face=std::find_if(std::begin(walls),std::end(walls),[&](const auto& candidate){return candidate.map==map;});
    require(face!=std::end(walls),"Missing native wall fixture for this Humvee spawn");
    auto wallHit=s.driveSurfaces.trace(face->point+face->normal*.1f,face->point-face->normal*.1f,false,true);
    require(wallHit.hit && wallHit.material==face->material &&
            obf2::length(wallHit.point-face->point)<.001f && obf2::dot(wallHit.normal,face->normal)>.9999f,
            "Original vehicle-layer wall face changed");
    require(selectVehicleSeat(0),"Could not return to Humvee driver");
    const auto normal=wallHit.normal;
    const auto wall=wallHit.point;
    const float yaw=std::atan2(-normal.x,-normal.z)*57.295779513f;
    vehicle.chassis={};
    vehicle.chassis.body.position=wall+normal*5.f;
    vehicle.chassis.body.position.y=s.level.groundContactAt(vehicle.chassis.body.position).height+.95f;
    vehicle.chassis.body.orientation=obf2::rotationYawPitchRoll(yaw,0,0);
    vehicle.chassis.body.velocity=normal*-5.f;
    bool received=false;float minimumClearance=100,maximumApproach=0;
    for(int tick=0;tick<100;++tick){
        advanceGroundDrive(1.f/30.f,0,1,false);
        const auto& body=vehicle.chassis.body;
        received|=obf2::dot(vehicle.chassis.pendingImpact.linear,normal)>.1f;
        const auto pose=obf2::translation(body.position)*body.orientation;
        float nose=100;
        for(const auto& v:vehicle.spec.hullVertices)
            nose=std::min(nose,obf2::dot(obf2::transformPoint(pose,v)-wall,normal));
        minimumClearance=std::min(minimumClearance,nose);
        maximumApproach=std::max(maximumApproach,-obf2::dot(body.velocity,normal));
    }
    WORLD_LOG("GroundDrive archived wall %.4f %.4f %.4f normal %.5f %.5f %.5f material %d impulse %d maxApproach %.4f minClearance %.4f",wall.x,wall.y,wall.z,normal.x,normal.y,normal.z,wallHit.material,int(received),maximumApproach,minimumClearance);
    require(received&&maximumApproach>3.f,"Humvee never received a PC hull contact while driving at the wall");
    require(minimumClearance>-.02f,"Humvee penetrated the wall during the drive");
    // Karkand's first sidewalk_1 has a ten-centimetre bevel beside level asphalt.
    const auto curb=std::find_if(s.level.objects.begin(),s.level.objects.end(),[](const auto& obj){
        return obf2::normalizeAssetPath(obj.templateName)=="sidewalk_1" &&
               obf2::length(obj.position-obf2::Vec3f{-163,149.849f,155})<.001f;
    });
    if(curb!=s.level.objects.end()){
        ProjectileWorld originalCurb;
        originalCurb.build(*s.library,s.registry,{*curb},nullptr,{},obf2::mesh::ColType::Vehicle);
        struct Sample { float x; unsigned wheel,ray; obf2::Vec3f point; float depth; };
        // Positions and end-to-plane depths are from the PC's wheel and triangle routines.
        const Sample samples[]={
            {-165.66f,0,0,{-164.148763f,149.799389f,155.727669f},.133756f},
            {-165.38f,0,0,{-163.909088f,149.879284f,155.747336f},.222301f},
            {-164.12f,3,1,{-163.977037f,149.856348f,152.842706f},.062186f},
            {-163.98f,3,1,{-163.858088f,149.895999f,152.852973f},.106459f}
        };
        for(const auto& sample:samples){
            const obf2::Vec3f origin{sample.x,150.65f,154.5f};
            const auto basis=obf2::rotationYawPitchRoll(26,0,0);
            const auto& wheel=vehicle.spec.wheels[sample.wheel];
            const auto mount=obf2::translation(origin)*basis*wheel.mount;
            const auto ray=vehicleWheelProbe(sample.ray,std::abs(wheel.contactVertices.front().y),
                origin,obf2::transformDirection(basis,{1,0,0}),obf2::transformPoint(mount,{}),
                obf2::transformDirection(mount,{0,1,0}),obf2::transformDirection(mount,{0,0,1}));
            const auto end=ray.origin+ray.delta;
            const auto hit=originalCurb.traceDisplacement(ray.origin,ray.delta,false,true);
            require(hit.hit && obf2::length(hit.point-sample.point)<.0001f &&
                    std::abs(obf2::dot(hit.point-end,hit.normal)-sample.depth)<.0001f,
                    "Wheel probe missed its stock Karkand curb contact");
        }
        // Drive over the curb in front of office_01. Both axles clear it before the building.
        vehicle.chassis={};
        auto& moving=vehicle.chassis.body;
        moving.position={-188.f,150.75f,141.6f};
        moving.orientation=obf2::rotationYawPitchRoll(0,0,0);
        moving.velocity={0,0,4.f};
        float frontReaction=0,rearReaction=0;
        const float startZ=moving.position.z;
        bool bodyImpact=false;
        for(int tick=0;tick<55;++tick){
            advanceGroundDrive(1.f/30.f,0,.75f,false);
            const auto& d=vehicle.chassis.previousDisplacement;
            frontReaction=std::max(frontReaction,std::abs(d[0].z)+std::abs(d[1].z));
            rearReaction=std::max(rearReaction,std::abs(d[2].z)+std::abs(d[3].z));
            bodyImpact|=obf2::length(vehicle.chassis.pendingImpact.linear)>.1f;
        }
        WORLD_LOG("GroundDrive Karkand curb traveled %.4f front bevel reaction %.6f rear %.6f",moving.position.z-startZ,frontReaction,rearReaction);
        require(moving.position.z>startZ+5.f && frontReaction>.002f && rearReaction>.002f && !bodyImpact,
                "Humvee axles did not cross the Karkand sidewalk bevel");
    }
}

void Bf2World::runVehicleHeightmapChecks() const{
    struct Sample{const char* level; obf2::Vec3f point; float height; obf2::Vec3f normal;};
    // Either side of an original heightmap-cell diagonal may have a different vehicle contact plane.
    static const Sample samples[]={
        {"dragon_valley",{-303.6250000000f, 0.0000000000f, -229.3750000000f}, 56.7203102112f, {0.0062490525f, 0.9998484850f, -0.0162475370f}},
        {"dalian_plant", {133.6250000000f, 0.0000000000f, -73.3750000000f}, 153.1620788574f, {0.0415588804f, 0.9976569414f, 0.0543462299f}},
        {"songhua_stalemate", {-219.6250000000f, 0.0000000000f, -209.3750000000f}, 164.1858978271f, {0.3320773840f, 0.9163383842f, -0.2237152904f}},
        {"strike_at_karkand", {455.9558105469f, 0, -29.9558124542f}, 94.6285095215f, {0.0809749514f, 0.8844617605f, -0.4595328271f}},
        {"sharqi_peninsula", {-58.0000038147f, 0, -835.4543457031f}, 77.5272140503f, {0.3353393972f, 0.8185023069f, 0.4664777219f}},
        {"gulf_of_oman", {322.5888977051f, 0, 905.4110717773f}, 59.4201278687f, {-0.1076996028f, 0.9737758040f, -0.2004030645f}},
        {"operation_clean_sweep", {-254.5627746582f, 0, 930.5627441406f}, 112.6453704834f, {0.0726608559f, 0.8942874670f, 0.4415544271f}},
        {"road_to_jalalabad", {-36.0000038147f, 0, -345.2977294922f}, 62.1379394531f, {0.2304225117f, 0.9207901955f, 0.3147234321f}},
        {"zatar_wetlands", {865.6391601562f, 0, 382.3608093262f}, 127.4607620239f, {-0.1381554306f, 0.9695118070f, 0.2023855895f}},
        {"operationharvest", {322.1065673828f, 0, -494.1065979004f}, 51.9135398865f, {0.4564039409f, 0.8570966721f, -0.2389156967f}},
        {"operationroadrage", {-701.3550415039f, 0, 563.3550415039f}, 30.5420131683f, {-0.1800232381f, 0.9670487642f, -0.1800232381f}},
    };
    const auto& level=state_->level;
    const auto name=obf2::normalizeAssetPath(level.name);
    const auto sample=std::find_if(std::begin(samples),std::end(samples),[&](const auto& r){return r.level==name;});
    if(sample==std::end(samples))throw std::runtime_error("No original terrain sample for this map");
    const auto contact=vehicleGroundContact(level,sample->point);
    if(contact.height!=sample->height || obf2::length(contact.normal-sample->normal)>1e-6f)
        throw std::runtime_error("Vehicle contact differs from the original terrain triangle");
    WORLD_LOG("GroundDrive verified original height and surface normal at %.8f %.8f",sample->point.x,sample->point.z);
}

void Bf2World::runVehicleChildContactChecks() const{
    const auto hit=state_->driveSurfaces.trace({-383.54592896f,36.27414703f,-305.00051880f},{-381.35061646f,36.08748245f,-303.63635254f},false,true);
    if(!hit.hit || hit.material!=6600 || obf2::length(hit.point-obf2::Vec3f{-381.40876468f,36.09242681f,-303.67248575f})>.00005f ||
       obf2::length(hit.normal-obf2::Vec3f{-1.f,0.f,0.f})>.00002f)
        throw std::runtime_error("Zatar cistern ladder contact differs from PC");
}

void Bf2World::runVegetationDriveChecks() const{
    const auto& s=*state_;
    // Original vehicle-layer hits and adjacent clear paths, measured with stock map transforms.
    struct Sample {const char* map; obf2::Vec3f from,to,point,normal,clearCenter,forward;};
    static const Sample samples[]={
        {"operation_clean_sweep", // me_olive04, native vehicle triangle 22
            {-510.50021362f, 38.25440216f, -23.80518532f},
            {-507.91430664f, 37.50654984f, -25.15445518f},
            {-509.22983434f, 37.88700472f, -24.46804156f},
            {-0.48061550f, -0.22581363f, 0.84735880f},
            {-507.84204102f, 37.88700485f, -21.80833054f},
            {0.88657064f, 0.00000000f, -0.46259323f}},
        {"operationharvest", // xp2_sprucetree_cluster01, native vehicle triangle 11
            {419.18994141f, 27.44356918f, 363.93417358f},
            {420.45123291f, 27.22009468f, 365.44824219f},
            {419.29446972f, 27.42504883f, 364.05965064f},
            {-0.75119206f, 0.16094250f, -0.64016247f},
            {416.98947144f, 27.42504883f, 365.97982788f},
            {0.64005491f, 0.00000000f, 0.76832917f}},
    };
    const auto level=obf2::normalizeAssetPath(s.level.name);
    const auto sample=std::find_if(std::begin(samples),std::end(samples),[&](const auto& value){
        return value.map==level;
    });
    if(sample==std::end(samples))throw std::runtime_error("Missing stock vegetation collision sample");
    const auto hit=s.driveSurfaces.trace(sample->from,sample->to,false,true);
    if(!hit.hit || hit.material!=93 || obf2::length(hit.point-sample->point)>.0002f ||
       obf2::dot(hit.normal,sample->normal)<.99999f)
        throw std::runtime_error("Vehicle missed the original tree collision face or material");
    const auto side=obf2::Vec3f{-sample->forward.z,0,sample->forward.x};
    for(float across:{-1.f,0.f,1.f})for(float above:{-.3f,.2f,.7f}){
        const auto center=sample->clearCenter+side*across+obf2::Vec3f{0,above,0};
        if(s.driveSurfaces.trace(center-sample->forward*2.5f,center+sample->forward*2.5f,false,true).hit)
            throw std::runtime_error("Original five-metre path alongside the tree was blocked");
    }
    WORLD_LOG("GroundDrive verified tree material %d and nine clear adjacent paths",hit.material);
}

void Bf2World::runHumveeRolloverChecks(){
    auto& s=*state_;
    if(obf2::normalizeAssetPath(s.level.name)!="sharqi_peninsula")throw std::runtime_error("Expected the original Sharqi hillside");
    const auto index=boardHumveeForChecks();
    auto& car=s.cars.at(s.assets[index].spawner);
    car.chassis={};
    auto& hull=car.chassis.body;
    hull.position={-180.f,102.75f,-160.f};
    hull.orientation=obf2::rotationYawPitchRoll(18,7,176);
    hull.velocity={.5f,-2.f,.6f};
    for(int tick=0;tick<120;++tick){
        const auto position=hull.position;
        const auto basis=hull.orientation;
        advanceGroundDrive(1.f/30.f,0,0,false);
        const auto& offsets=car.chassis.previousDisplacement;
        if(std::any_of(offsets.begin(),offsets.end(),[](auto v){return obf2::dot(v,v)>0;}))
            throw std::runtime_error("Original Sharqi rollover acquired a wheel contact");
        std::printf("ROLLOVER %d %.9f %.9f %.9f",tick,position.x,position.y,position.z);
        for(int col=0;col<3;++col)for(int row=0;row<3;++row)std::printf(" %.9f",basis.m[col*4+row]);
        std::printf(" %zu\n",car.bodyContacts.size());
    }
}


#include "../host/jet_flight_checks.inc"
#include "../host/helicopter_flight_checks.inc"
#include "../host/zatar_flight_checks.inc"
#include "../host/daqing_flight_checks.inc"
#include "../host/songhua_flight_checks.inc"
#include "../host/smoke_flight_checks.inc"

std::size_t Bf2World::boardAircraftForAudioCheck(std::string_view model){
    beginRound();
    auto& s=*state_;
    std::string reason;
    float heading=0;
    for(const auto& flag:s.round.flags())
        if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
    for(std::size_t i=0;i<s.assets.size();++i){
        const auto& asset=s.assets[i];
        if(asset.templateName!=model || !asset.driver || asset.driver->entries.empty())continue;
        s.body.position=obf2::transformPoint(asset.transform()*asset.driver->entries.front().pose,{});
        equipment().stow();
        if(useVehicle(heading) && s.occupiedVehicle==i && s.seatNumber==0)return i;
    }
    throw std::runtime_error("Could not board aircraft on the original gameplay layer");
}

void Bf2World::runVehicleChecks(const WingCapture& capture,const StickCapture& stickCapture,
                                const std::function<void()>& checkSeatWheel){
    auto& s=*state_;
    auto verify=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    beginRound();float heading=0;
    std::set<std::string> countermeasureChecks;
    verify(!useVehicle(heading),"Undeployed player boarded a vehicle");
    std::string reason;
    for(const auto& flag:s.round.flags())
        if(flag.owner()==2 && deploy({2,5,flag.definition().id},reason))break;
    verify(s.playerDeployed,"Seat replay requires a live deployment");
    // Start at a real home spawn while initially delayed vehicles appear.
    // Neutral pads remain covered by the separate control-point capture tests.
    float waitLimit=0.f;
    for(size_t pad:s.emptySpawners){
        const auto& site=s.gameplay.spawners.at(pad);
        const int owner=s.round.owner(site.controlPointId);
        if(site.templateByTeam.contains(owner))waitLimit=std::max(waitLimit,s.padTiming.at(pad).initialSeconds());
    }
    if(waitLimit>0){
        const auto feet=renderedFeet();
        for(int tick=0;tick<int(std::ceil(waitLimit*30))+2;++tick)
            advanceEncounter(1.f/30.f,{feet.x,feet.y+1.65f,feet.z});
    }

    s.body.position=s.origin+obf2::Vec3f{0,5000,0};
    verify(!useVehicle(heading),"Player boarded outside the original entry radius");
    size_t boarded=0,exited=0;
    obf2::Vec3f lastEntry{};
    for(const auto& asset:s.assets){
        if(!asset.driver || !asset.driver->camera || !asset.driver->exit.primary)continue;
        const auto& rig=*asset.driver;
        for(const auto& entry:rig.entries){
            lastEntry=obf2::transformPoint(asset.transform()*entry.pose,{});
            s.body.position=lastEntry;
            verify(useVehicle(heading) && inVehicle(),"Original entry point failed to board");
            const auto& selected=s.assets.at(*s.occupiedVehicle);
            verify(occupiedSeat()==0 && !selectVehicleSeat(-1) && !selectVehicleSeat(8),
                   "Driver entry or seat range changed");
            if(checkSeatWheel)checkSeatWheel();
            for(int i=1;i<=7;++i){
                const auto& positions=selected.driver->passengers;
                const auto* passenger=i<=int(positions.size())?&positions[i-1]:nullptr;
                const auto eye=passenger?passenger->eye(s.localSoldierProfile->cameraY[1]):std::nullopt;
                const bool supported=eye.has_value();
                verify(selectVehicleSeat(i)==supported && occupiedSeat()==(supported?i:0),"Wrong seat selection");
                if(!passenger)continue;
                if(supported){
                    auto expected=obf2::translation(s.origin*-1.f)*selected.transform()*eye.value();
                    auto actual=vehicleCamera();
                    for(int k=0;k<16;++k)verify(std::abs(actual.m[k]-expected.m[k])<.00001f,"Wrong passenger camera");
                    std::printf("CREW CAMERA %s %d %.7f %.7f %.7f %.7f %.7f %.7f",selected.templateName.c_str(),i+1,
                                selected.position.x,selected.position.y,selected.position.z,selected.rotation.x,selected.rotation.y,selected.rotation.z);
                    for(float v:(obf2::translation(s.origin)*actual).m)std::printf(" %.8f",v);
                    std::putchar('\n');
                    for(int candidate=0;candidate<4;++candidate){
                        const auto p=passenger->exit.candidate(selected.driver->exit,selected.transform(),candidate);
                        if(p)std::printf("CREW EXIT CANDIDATE %s %d %d %.8f %.8f %.8f %.8f\n",
                            selected.templateName.c_str(),i+1,candidate,p->x,p->y,p->z,
                            passenger->exit.heading(selected.transform()));
                    }
                    if(useVehicle(heading)){
                        const auto feet=s.body.position;
                        verify(!inVehicle(),"Passenger dismount retained seat");
                        std::printf("CREW DISMOUNT %s %d %.8f %.8f %.8f %.8f\n",
                            selected.templateName.c_str(),i+1,feet.x,feet.y,feet.z,heading);
                        s.body.position=lastEntry;
                        verify(useVehicle(heading) && occupiedSeat()==0 && s.assets[*s.occupiedVehicle].spawner==selected.spawner,
                               "Crew replay could not re-enter at the same entry");
                    }else{
                        verify(occupiedSeat()==i,"Blocked exit lost the crew station");
                        std::printf("CREW EXIT BLOCKED %s %d\n",selected.templateName.c_str(),i+1);
                    }
                    verify(selectVehicleSeat(0) && occupiedSeat()==0,"Return to driver failed");
                }
                std::printf("CREW POSITION %s %d %s %s\n",selected.templateName.c_str(),i+1,passenger->name.c_str(),supported?"camera":"pending");
            }
            const auto native=selected.transform()*selected.driver->camera.value();
            const auto view=vehicleCamera();
            const auto camera=obf2::transformPoint(view,{})+s.origin;
            verify(obf2::length(camera-obf2::transformPoint(native,{}))<.001f,"Wrong camera position");
            for(int i=0;i<12;++i)verify(std::abs(view.m[i]-native.m[i])<.00001f,"Wrong seated camera rotation");
            std::printf("DRIVER CAMERA %s %.7f %.7f %.7f %.7f %.7f %.7f",selected.templateName.c_str(),selected.position.x,
                        selected.position.y,selected.position.z,selected.rotation.x,selected.rotation.y,selected.rotation.z);
            for(float v:(obf2::translation(s.origin)*view).m)std::printf(" %.8f",v);
            std::putchar('\n');
            std::set<int> groupIds;
            for(const auto& item:selected.driver->items)if(item.itemIndex>0)groupIds.insert(item.itemIndex);
            if(countermeasureChecks.insert(selected.templateName).second){
                s.countermeasures.reset();
                VehicleButtons buttons;
                auto tick=[&](unsigned time,bool stick,bool chord){
                    auto input=buttons.update(true,true,chord,0,stick,time);
                    advanceCountermeasures(.01f,input.countermeasure);
                };
                tick(0,false,false);tick(10,true,false);tick(20,true,true);tick(30,false,false);
                verify(countermeasurePoses().empty(),"Two-stick chord triggered a vehicle effect");
                tick(40,true,false);tick(60,false,false);
                const bool hasEmitter=std::any_of(selected.driver->items.begin(),selected.driver->items.end(),
                    [](const DriverRig::MountedItem& item){return item.input=="piflarefire";});
                verify(countermeasurePoses().empty()!=hasEmitter,"Driver countermeasure disagrees with seat input");
                std::printf("DRIVER COUNTERMEASURE %s %s\n",selected.templateName.c_str(),
                            countermeasurePoses().empty()?"none":countermeasurePoses().front().bundle.c_str());
            }
            for(int expected:groupIds){
                verify(vehicleWeaponGroup()==expected,"Wrong driver selection order");
                verify(nextVehicleWeapon()==(groupIds.size()>1),"Driver weapon switch availability");
            }
            if(!groupIds.empty())verify(vehicleWeaponGroup()==*groupIds.begin(),"Driver weapon group wrap failed");
            std::printf("DRIVER GROUPS %s",selected.templateName.c_str());
            for(int group:groupIds)std::printf(" %d",group);
            std::putchar('\n');
            if(selected.driver->aircraft){
                std::printf("PILOT %s %.7f %.7f %.7f %.7f %.7f %.7f",selected.templateName.c_str(),
                            selected.position.x,selected.position.y,selected.position.z,
                            selected.rotation.x,selected.rotation.y,selected.rotation.z);
                auto actual=obf2::translation(s.origin)*view;
                for(float v:actual.m)std::printf(" %.8f",v);
                std::putchar('\n');
            }
            if(auto engines=s.jetDrives.find(selected.spawner); engines!=s.jetDrives.end() && !engines->second.empty()){
                // The instrumented pilot tick must use the moving airframe's entering pose and velocity.
                const auto& rigid=s.jetBodies.at(selected.spawner).chassis;
                for(int i=0;i<85;++i)advanceAircraftDrive(1.f/30.f,1.f,false);
                const auto enteringHull=rigid.pose();
                const auto enteringBody=rigid.rigid.body;
                advanceAircraftDrive(1.f/30.f,1.f,false);
                verify(engines->second.size()==2,"Stock aircraft is missing an engine");
                auto forward=obf2::transformDirection(selected.transform(),{0,0,1});
                const auto& left=engines->second.front().contribution;
                const auto& right=engines->second.back().contribution;
                for(const auto& drive:engines->second){
                    const auto engine=enteringHull*drive.spec.attachment;
                    const auto origin=obf2::transformPoint(engine,{});
                    const auto axis=obf2::transformDirection(engine,{0,0,1});
                    const auto expected=fixedWingDrive(axis,enteringBody.velocity,drive.engine.rpm,origin.y,
                        s.densityZeroHeight,drive.spec.referenceSpeed,drive.spec.differential,drive.spec.torque);
                    verify(drive.engine.rpm>0 && obf2::dot(drive.contribution.acceleration,axis)>0.f &&
                           obf2::length(drive.contribution.acceleration-expected.acceleration)<1.e-4f &&
                           obf2::length(drive.contribution.point-origin)<.0002f,"Moving engine input or location disagrees");
                    // Preserve the full authored engine spool test in its measured still-air reference condition.
                    FixedWingEngine reference;
                    EnginePointAcceleration output{};
                    for(int tick=0;tick<390;++tick)
                        output=reference.step(drive.spec,enteringHull,{},s.densityZeroHeight,true,1.f);
                    verify(obf2::dot(output.acceleration,axis)>10.f,"Original still-air spool failed");
                }
                verify(obf2::length(left.point-right.point)>2 && obf2::length(left.point-right.point)<4,
                       "Engine mount separation outside original stock pair");
                std::printf("JET DRIVE PASS %s engines=%zu totalLongitudinal=%.8f\n",selected.templateName.c_str(),
                            engines->second.size(),obf2::dot(left.acceleration+right.acceleration,forward));
                for(const auto& wing:s.jetWings.at(selected.spawner)){
                    const auto frame=airborneWing(wing.mount,obf2::Mat4::identity(),0,{},{},
                                                  s.basePhysics.gravity,s.densityZeroHeight);
                    std::printf("WING MOUNT %s %s %s %d %.7f %.7f %.7f %.7f %.7f %.7f\n",
                                selected.templateName.c_str(),wing.name.c_str(),
                                wing.pitchInput.empty()?"-":wing.pitchInput.c_str(),wing.regulated,
                                frame.point.x,frame.point.y,frame.point.z,
                                frame.normal.x,frame.normal.y,frame.normal.z);
                    verify(obf2::length(frame.acceleration)==0.f,"Still-air wing fixture produced lift");
                    const auto point=obf2::transformPoint(enteringHull,wing.mount.position+wing.mount.pressureOffset);
                    const auto expected=airborneWing(wing.mount,enteringHull,wing.control.pitch,enteringBody.velocityAt(point),
                                                     {},s.basePhysics.gravity,s.densityZeroHeight);
                    verify(obf2::length(wing.contribution.acceleration-expected.acceleration)<.0001f,
                           "Wing contribution ignored the moving point velocity");
                }
                unsigned yawSurfaces=0;
                if(capture)capture(selected,0,s.jetSurfacePoses);
                for(float demand:{1.f,-1.f,0.f}){
                    for(int tick=0;tick<31;++tick)advanceAircraftDrive(1.f/30.f,0.f,false,{demand,0,0});
                    const auto priorWings=s.jetWings.at(selected.spawner);
                    const auto priorHull=rigid.pose();
                    const auto priorBody=rigid.rigid.body;
                    advanceAircraftDrive(1.f/30.f,0.f,false,{demand,0,0});
                    for(const auto& wing:s.jetWings.at(selected.spawner)){
                        if(wing.pitchInput=="piyaw"){
                            if(demand==1.f)++yawSurfaces;
                            verify(std::abs(wing.control.pitch-demand*wing.actuator.maximum)<1.e-4f,
                                   "Jet rudder did not follow original pilot yaw limits");
                            verify(s.jetSurfacePoses.contains({selected.spawner,wing.geometryPart})==(demand!=0),
                                   "Jet rudder geometry did not follow pilot input and release");
                        }else if(wing.regulated){
                            auto prior=std::find_if(priorWings.begin(),priorWings.end(),[&](const auto& w){return w.name==wing.name;});
                            verify(prior!=priorWings.end(),"Flap disappeared during flight");
                            auto control=prior->control;
                            control.advance(wing.actuator,control.regulatorDemand);
                            auto point=obf2::transformPoint(priorHull,wing.mount.position+wing.mount.pressureOffset);
                            auto velocity=priorBody.velocityAt(point);
                            auto load=airborneWing(wing.mount,priorHull,control.pitch,velocity,{},s.basePhysics.gravity,s.densityZeroHeight);
                            control.regulate(wing.mount,load,priorHull,velocity,s.basePhysics.gravity);
                            verify(std::abs(control.regulatorDemand-wing.control.regulatorDemand)<.0001f &&
                                   std::abs(control.pitch-wing.control.pitch)<.0001f,"Moving landing flap lost its original regulator");
                        }
                    }
                    if(capture)capture(selected,demand,s.jetSurfacePoses);
                }
                if(stickCapture)stickCapture(selected,{},s.jetSurfacePoses);
                for(int hz:{72,90,120}){
                    pause();
                    const float dt=1.f/hz;
                    const AircraftStickFrame small{.2379f,.2485f,297.37f},neutral{};
                    auto xrFrame=[&](const AircraftStickFrame& stick){
                        // Same movement and pilot update order as the OpenXR display loop.
                        advance(dt,0,0,0,false,false);
                        advanceAircraftDrive(dt,0,false,{},&stick);
                    };
                    for(int i=0;i<12;++i)xrFrame(small);
                    verify(!s.pilotMouse.armed && s.pilotMouse.fraction==std::array<float,2>{},
                           "Held pilot stick moved before neutral after pause or boarding");
                    xrFrame(neutral);
                    std::array<double,2> total{};
                    std::array<int,2> consumed{};
                    int surfaceFrames=0;
                    for(int frame=0;frame<2*hz;++frame){
                        const bool physicsTick=s.engineSeconds+dt>=1./30.;
                        xrFrame(small);
                        // r194 truncates the accumulated displacement to whole mouse counts.
                        total[0]+=(small.x-.22)/.78*small.speed*dt;
                        total[1]-=(small.y-.22)/.78*small.speed*dt;
                        for(size_t axis=0;axis<2;++axis){
                            const int whole=int(total[axis]);
                            if(physicsTick)consumed[axis]=whole;
                            verify(s.pilotMouse.pending[axis]==whole-consumed[axis] &&
                                   std::abs(s.pilotMouse.fraction[axis]-(total[axis]-whole))<.0001,
                                   "XR display frame lost part of a pilot input count");
                        }
                        for(const auto& wing:s.jetWings.at(selected.spawner))
                            if((wing.pitchInput=="pipitch"||wing.pitchInput=="piroll") && wing.control.pitch!=0.f){++surfaceFrames;break;}
                    }
                    verify(surfaceFrames>0 && consumed[0]>0 && consumed[1]<0,"Small XR pilot inputs did not reach the wing surfaces");
                    std::printf("PILOT XR FRAMES %s hz=%d frames=%d rollCounts=%d pitchCounts=%d surfaceFrames=%d\n",
                                selected.templateName.c_str(),hz,2*hz,consumed[0],consumed[1],surfaceFrames);
                    for(int frame=0;frame<2*hz;++frame)xrFrame(neutral);
                }
                for(const AircraftStickFrame right:std::initializer_list<AircraftStickFrame>{
                      {1,0,300},{},{-1,0,300},{},{0,1,300},{},{0,-1,300},{}}){
                    for(int tick=0;tick<36;++tick)advanceAircraftDrive(1.f/30.f,0.f,false,{},&right);
                    unsigned controlled=0;
                    for(const auto& wing:s.jetWings.at(selected.spawner)){
                        if(wing.pitchInput!="pipitch" && wing.pitchInput!="piroll")continue;
                        ++controlled;
                        // Stock r194 at 300 counts/s for one BF2 tick emits 10 counts.
                        // The original F-15 and Su-34 air map returns +/-0.51 per axis.
                        const float signal=wing.pitchInput=="pipitch"?right.y*-.51f:right.x*.51f;
                        const float expected=std::copysign(1.f,wing.actuator.acceleration)*signal*wing.actuator.maximum;
                        verify(std::abs(wing.control.pitch-expected)<.0001f,"Right stick disagrees with original PC pilot axis");
                        verify(s.jetSurfacePoses.contains({selected.spawner,wing.geometryPart})==(signal!=0),
                               "Right stick did not change the original wing geometry part");
                    }
                    verify(controlled==(selected.templateName=="usair_f15"?4u:6u),
                           "Unexpected stock count of pitch and roll surfaces");
                    if(stickCapture)stickCapture(selected,right,s.jetSurfacePoses);
                    std::printf("PILOT RIGHT STICK %s x=%g y=%g surfaces=%u\n",selected.templateName.c_str(),right.x,right.y,controlled);
                }
                const auto& crew=selected.driver->passengers;
                for(size_t slot=0;slot<crew.size();++slot){
                    if(!crew[slot].camera || !crew[slot].exit.primary)continue;
                    for(int tick=0;tick<120;++tick)advanceAircraftDrive(1.f/30.f,1.f,false,{1,0,0});
                    verify(engines->second.front().engine.rpm>0.f,"Pilot throttle failed before leaving the seat");
                    const AircraftStickFrame right{.8f,-.9f,300};
                    advanceAircraftDrive(.008f,1.f,false,{},&right);
                    verify(s.pilotMouse.pending[0]!=0 && s.pilotMouse.pending[1]!=0,
                           "Pilot mouse test did not create a sub-tick input");
                    verify(selectVehicleSeat(int(slot+1)),"Could not enter original jet crew position");
                    verify(s.pilotMouse.pending==std::array<int,2>{} &&
                           s.pilotMouse.fraction==std::array<float,2>{},
                           "Seat change retained the previous pilot's pending mouse motion");
                    for(int tick=0;tick<31;++tick)advanceAircraftDrive(1.f/30.f,1.f,false,{1,0,0},&right);
                    const auto unpoweredHull=rigid.pose();
                    const auto unpoweredVelocity=rigid.rigid.body.velocity;
                    advanceAircraftDrive(1.f/30.f,1.f,false,{1,0,0},&right);
                    for(const auto& drive:engines->second){
                        auto engine=unpoweredHull*drive.spec.attachment;
                        auto forward=obf2::transformDirection(engine,{0,0,1});
                        const auto passive=fixedWingDrive(forward,unpoweredVelocity,0.f,obf2::transformPoint(engine,{}).y,
                            s.densityZeroHeight,drive.spec.referenceSpeed,drive.spec.differential,drive.spec.torque);
                        verify(drive.engine.rpm==0.f && obf2::length(drive.contribution.acceleration-passive.acceleration)<.0001f,
                               "Crew station drove the pilot's jet engines");
                    }
                    for(const auto& wing:s.jetWings.at(selected.spawner))
                        if(!wing.pitchInput.empty())verify(wing.control.pitch==0.f,
                                    "Crew station retained or applied a pilot control");
                    verify(selectVehicleSeat(0),"Could not return to the original jet pilot position");
                    advanceAircraftDrive(1.f/30.f,0.f,false,{});
                    for(const auto& wing:s.jetWings.at(selected.spawner))
                        if(!wing.pitchInput.empty())verify(wing.control.pitch==0.f,
                                    "Returning to pilot revived an old crew input");
                    std::printf("PILOT SEAT NEUTRAL %s crew=%zu\n",selected.templateName.c_str(),slot+1);
                }
                verify(yawSurfaces==2,"Stock jet did not render both authored rudders");
                std::printf("WING CONTROL PASS %s rudders=%u\n",selected.templateName.c_str(),yawSurfaces);
            }
            const auto before=s.body.position;
            advance(.05f,1,1,.8f,true,true);
            verify(obf2::length(before-s.body.position)<.0001f,"Infantry movement moved a seated player");
            const int ammo=s.weapon().ammo;
            auto action=advanceWeapon(.05f,true,true,{},{},{0,0,1});
            verify(!action.shot && !action.reloadStarted && ammo==s.weapon().ammo,"Seat accepted handheld input");
            ++boarded;
            if(useVehicle(heading)){
                verify(!inVehicle(),"Clear vehicle exit retained its occupant");
                if(auto drives=s.jetDrives.find(selected.spawner);drives!=s.jetDrives.end() && !drives->second.empty()){
                    advanceAircraftDrive(1.f/30.f,1.f,false);
                    for(const auto& drive:drives->second)
                        verify(drive.engine.rpm==0,"Dismounted jet accepted pilot throttle");
                }
                obf2::server::BodyState contact{};
                contact.position=s.body.position;
                obf2::server::soldierVsMeshes(contact,contact.position,s.physics,*s.collision);
                verify(std::abs(contact.positionAdjust.x)<.001f && std::abs(contact.positionAdjust.z)<.001f,
                       "Vehicle exit leaves a lateral penetration");
                ++exited;
            }else{
                verify(inVehicle(),"Blocked exit lost its occupant");
                std::printf("BLOCKED EXIT %zu %s\n",selected.spawner,selected.templateName.c_str());
                s.occupiedVehicle.reset();
            }
        }
        std::printf("BOARD ASSET %s %zu\n",asset.templateName.c_str(),rig.entries.size());
    }
    verify(boarded && exited,"No working vehicle entry and exit on this map");
    s.body.position=lastEntry;
    verify(useVehicle(heading) && inVehicle(),"Reentry failed after dismount");
    verify(s.lastChoice && commitSuicide(*s.lastChoice) && !inVehicle(),"Death retained vehicle occupancy");
    verify(!useVehicle(heading),"Dead soldier boarded a vehicle");
    reset();verify(!inVehicle(),"Stale occupancy after round reset");
    std::printf("SEAT PASS %zu entries %zu exits %zu blocked\n",boarded,exited,boarded-exited);
}
#endif

void Bf2World::runOfflineChecks(){
    preparePractice();
    auto& s=*state_;unsigned checks=0;
    auto require=[&](bool v,const char* why){++checks;if(!v)throw std::runtime_error(why);};
    require(s.projectiles.triangleCount()>100000,"Map collision absent");
    const auto& sniper=s.kitWeapons[2][1][0];
    const auto& shotgun=s.kitWeapons[2][4][0];
    const auto& pistol=s.kitWeapons[2][1][1];
    require(sniper.aiMinRange==30 && sniper.aiMaxRange==125 && pistol.aiMinRange==0 && pistol.aiMaxRange==35,
            "Sniper primary and pistol lost their original AI engagement ranges");
    require(sniper.aiFiringPose==BotSoldierPose::Lying && pistol.aiFiringPose==BotSoldierPose::Crouching &&
            shotgun.aiFiringPose==BotSoldierPose::Standing,"Native AI firing posture was lost in the loadout");
    require(shotgun.pellets==8 && shotgun.pelletDeviation==3 && shotgun.aiMaxRange==35,
            "Imported engineer shotgun lost its native pellet batch or AI range");
    const auto& support=s.kitWeapons[2][3][0].tracer;
    require(support.mesh=="p_tracer_g" && !support.visible(1) && !support.visible(2) &&
            support.visible(3) && !support.visible(4) && support.visible(6) &&
            !s.kitWeapons[2][5][0].tracer.visible(3),"Support and Medic tracer settings differ from the PC projectile templates");
    require(shotgun.falloff.at(shotgun.damage,30)==30 && shotgun.falloff.at(shotgun.damage,65)==19 &&
            shotgun.falloff.at(shotgun.damage,150)==8 && pistol.falloff.at(pistol.damage,150)==14,
            "Projectile distance damage does not match authored endpoints");
    s.hud.showDeployment(false);
    require(std::size(s.level.kits[2])==7,"Native US kit count");
    for(int i=0;i<7;i++){
        s.hud.clickDeployment(160,(106+66*i)*1.2f);s.hud.showDeployment(false);
        for(int frame=0;frame<3;frame++){s.hud.update(.05f,{},0,s.encounter,s.weapon(),1,s.objective);s.hud.showDeployment(false);}
        require(s.hud.selectedNativeKit()==s.level.kits[2][i],"Original kit row does not select its actual loadout");
        require(!s.hud.takeDeployment(),"Selecting a kit must not deploy automatically");
        for(int row=0;row<7;row++){
            const auto key="KitName"+std::to_string(row)+"String";
            require(std::any_of(s.hud.pieces().begin(),s.hud.pieces().end(),[&](const auto* p){return p->node&&p->node->textVariable==key&&!p->geometry.indices.empty()&&p->tint.a>0;}),"Original deployment lost a kit label");
        }
    }
    s.hud.clickDeployment(1165,656);
    auto selected=s.hud.takeDeployment();
    require(selected&&selected->team==2&&selected->kit==6&&selected->point>0,"Original Done button does not submit the current kit and spawn");
    require(!s.hud.takeDeployment(),"Deployment request must be consumed once");
    s.hud.hideDeployment();s.hud.showDeployment(false);
    require(s.hud.selectedNativeKit()==s.level.kits[2][6],"Reopening deployment loses the selected kit");
    s.hud.hideDeployment();
    GeneralOptions opaque;opaque.values[0]=opaque.values[1]=0;s.hud.options(opaque);
    for(int i=0;i<30;i++)s.hud.update(.05f,{},90,s.encounter,s.weapon(),1,s.objective);
    std::map<const obf2::hud::Node*,float> alphaBefore;for(auto* p:s.hud.pieces())if(p->node)alphaBefore[p->node]=p->tint.a;
    GeneralOptions clear;clear.values[0]=clear.values[1]=1;clear.values[3]=0;s.hud.options(clear);
    for(int i=0;i<30;i++)s.hud.update(.05f,{},90,s.encounter,s.weapon(),1,s.objective);
    bool faded=false;for(auto* p:s.hud.pieces())if(p->node&&alphaBefore.contains(p->node)&&p->tint.a<alphaBefore[p->node]-.5f)faded=true;
    // Fully transparent plates may be culled rather than emitted with alpha 0.
    for(auto [node,alpha]:alphaBefore)if(alpha>.5f&&std::none_of(s.hud.pieces().begin(),s.hud.pieces().end(),[&](auto* p){return p->node==node;}))faded=true;
    require(faded,"Original HUD transparency slider did not change drawn geometry");
    require(std::abs(s.hud.manager().values()["MinimapDelayedMapAngle"])<.01f,"Static minimap option kept rotating");
    s.hud.options(GeneralOptions{});
    for(int kit=0;kit<7;kit++){
        reset();
        std::string reason;require(deploy({2,kit,selected->point},reason),"Native US base could not spawn a selected kit");
        require(s.equipment.kit().name==s.level.kits[2][kit],"Deployed loadout differs from native menu choice");
        require(obf2::length(s.body.position-s.origin)>100,"Native base was silently moved back to Hotel");
        auto before=s.body.position;for(int i=0;i<10;i++)advance(1.f/72,0,0,0,false,false);
        require(obf2::length(s.body.position-before)<1,"Native spawn snaps to an obsolete scene boundary");
        require(s.weapon().ammo==s.weapon().definition.capacity,"Selected kit did not receive its own ammunition");
        const auto serial=s.deploymentSerial;const auto active=s.equipment.selectedKit();s.weapon().ammo=0;
        require(deploy({2,(kit+1)%7,selected->point},reason),"Live next-kit selection rejected");
        require(s.equipment.selectedKit()==active&&s.weapon().ammo==0&&s.deploymentSerial==serial,"Live kit menu teleported or resupplied the player");
    }
    reset();
    const int objectiveId=s.objective.definition().id,baseId=selected->point;
    auto updateDeployment=[&]{s.hud.update(.05f,s.origin,0,s.encounter,s.weapon(),1,s.objective);s.hud.showDeployment(false);};
    auto hudOwner=[&]{for(const auto& point:s.hud.manager().controlPoints())if(point.id==objectiveId)return point.team;return -1;};
    updateDeployment();
    require(s.hud.manager().spawnScreen().chosenPoint()==baseId,"Initial base selection lost");
    for(int i=0;i<10000&&s.objective.owner()!=0;i++)s.objective.advance(.05f,s.objective.definition().position,true,{});
    updateDeployment();
    require(s.objective.owner()==0&&hudOwner()==0,"Neutralised flag kept its old map owner");
    require(s.hud.manager().spawnScreen().chosenPoint()==baseId,"Neutralisation moved the selected friendly spawn");
    std::string reason;
    require(!deploy({2,5,objectiveId},reason),"Neutral flag allowed a deployment");
    for(int i=0;i<10000&&!s.objective.captured();i++)s.objective.advance(.05f,s.objective.definition().position,true,{});
    updateDeployment();
    require(hudOwner()==2,"Captured flag did not update the original map");
    const auto& points=s.hud.manager().spawnScreen().markerPoints();
    require(std::find(points.begin(),points.end(),objectiveId)!=points.end(),"Captured flag has no friendly spawn circle");
    require(s.hud.manager().spawnScreen().chosenPoint()==baseId,"New spawn circle changed the selected control-point ID");
    for(auto* piece:s.hud.pieces()){
        auto texture=piece->texture;
        if(texture.empty()&&!piece->geometry.ranges.empty()&&!piece->geometry.ranges[0].maps.empty())texture=piece->geometry.ranges[0].maps[0];
        require(texture.find("Vehicles/Icons/Minimap/")==std::string::npos,"Practice deployment displayed an unspawned vehicle");
    }
    require(deploy({2,5,objectiveId},reason),"Captured native Hotel point refused to spawn");
    require(obf2::length(s.body.position-s.objective.definition().position)<80,"Captured-point deployment used the wrong location");
    s.hud.manager().spawnScreen().mutableChoice().marker=int(std::find(points.begin(),points.end(),objectiveId)-points.begin());
    s.hud.manager().spawnScreen().markDirty();
    s.objective.reset();updateDeployment();
    require(hudOwner()==1&&s.hud.manager().spawnScreen().chosenPoint()==0,"Lost spawn silently changed to another point");
    // A dead player cannot use a previously selected point that has been lost.
    for(int i=0;i<20000&&s.encounter.alive();i++)s.encounter.advance(.05f,s.origin,1.65f,[](auto,auto){return true;});
    const auto serialBefore=s.deploymentSerial;
    require(!s.encounter.alive()&&!deploy({2,5,objectiveId},reason)&&s.deploymentSerial==serialBefore,"Stale spawn choice bypassed ownership validation");
    auto actorsBefore=s.encounter.enemies();auto generation=s.encounter.generation();
    require(deploy({2,6,baseId},reason)&&s.encounter.alive()&&s.equipment.kit().name==s.level.kits[2][6],"Death-to-deployment did not equip the new kit");
    require(s.encounter.generation()==generation&&s.deploymentSerial==serialBefore+1,"Respawn restarted the round or failed to move the player");
    for(size_t i=0;i<actorsBefore.size();i++)require(s.encounter.enemies()[i].health==actorsBefore[i].health,"Respawn reset enemy health");
    s.hud.hideDeployment();
    s.equipment.selectKit(5);reset();
    for(auto& e:s.encounter.enemies()){
        require(!s.trace(s.origin+obf2::Vec3f{0,1.5f,0},e.feet+obf2::Vec3f{0,1.2f,0}).hit,"Enemy hidden behind wall at start");
        require(s.trace(e.feet+obf2::Vec3f{0,.3f,0},e.feet-obf2::Vec3f{0,.3f,0}).hit,"Enemy has no ground");
    }
    startEncounter();s.weapon().cycleFireMode();for(int i=0;i<220;i++)advanceEncounter(1.f/72,{0,1.65f,0});
    require(s.encounter.phase()==EncounterPhase::Fighting,"Real-map countdown");
    const auto actors=s.encounter.enemies();
    advanceWeapon(.02f,false,false,{},{},{});
    for(const auto& e:actors){
        auto target=toRender(e.feet+obf2::Vec3f{0,1.2f,0});auto aim=obf2::normalize(obf2::Vec3f{target.x,target.y-1.5f,target.z});
        for(int shot=0;shot<4;shot++){
            advanceWeapon(.02f,true,false,{0,1.5f,0},{0,1.5f,0},{aim.x,aim.y,aim.z});
            for(int i=0;i<30;i++)advanceWeapon(.02f,false,false,{0,1.5f,0},{0,1.5f,0},{aim.x,aim.y,aim.z});
        }
    }
    require(s.encounter.kills()==3&&s.encounter.phase()==EncounterPhase::Intermission,"Real-map shots cannot finish wave");
    require(s.weapon().ammo==18,"Encounter ammo consumption");
    require(advanceWeapon(.01f,false,true,{},{},{}).reloadStarted,"Map reload start");
    for(int i=0;i<350;i++)advanceWeapon(1.f/72,false,false,{},{},{});
    require(s.weapon().ammo==30&&s.weapon().spareMagazines==3,"Map reload finish");
    // An in-flight round owns its damage. Changing equipment, or briefly
    // opening the menu, cannot transform it into the new weapon's projectile.
    startEncounter();for(int i=0;i<230;i++)advanceEncounter(1.f/72,{0,1.65f,0});
    auto target=toRender(s.encounter.enemies().front().feet+obf2::Vec3f{0,1.2f,0});
    auto aim=obf2::normalize(obf2::Vec3f{target.x,target.y-1.5f,target.z});
    const float originalVelocity=s.weapon().definition.velocity,originalLifetime=s.weapon().definition.lifetime,damage=s.weapon().definition.damage;
    s.weapon().definition.velocity=10;s.weapon().definition.lifetime=10;advanceWeapon(.01f,false,false,{},{},{});
    require(advanceWeapon(.01f,true,false,{0,1.5f,0},{0,1.5f,0},{aim.x,aim.y,aim.z}).shot,"Snapshot test shot not fired");
    require(s.bullets.size()==1,"Snapshot test projectile missing");
    auto bullet=s.bullets.front();for(int i=0;i<100;i++)pauseWeapon();
    require(s.bullets.size()==1&&s.bullets.front().life==bullet.life&&obf2::length(s.bullets.front().position-bullet.position)==0,"Opening the menu deleted or advanced the bullet");
    s.weapon().definition.velocity=originalVelocity;s.weapon().definition.lifetime=originalLifetime;
    require(s.equipment.equip(5),"Knife slot not available for switch test");
    unsigned contacts=0;
    for(int i=0;i<200&&!s.bullets.empty();i++){
        auto frame=advanceWeapon(.05f,false,false,{},{},{});
        for(const auto& contact:frame.impacts){
            ++contacts;
            const auto* sound=impactSound(contact);
            require(contact.projectile==bullet.material && contact.surface==24 && sound && sound->clips.size()==7,
                    "Holstering changed the in-flight soldier impact sound");
            for(const auto& clip:sound->clips)
                require(!clip.samples.empty() && clip.spatial && std::abs(clip.volume-.78f)<.00001f &&
                        clip.referenceDistance==3 && clip.rate==22050,"Incorrect original tissue impact audio");
        }
    }
    require(contacts==1,"One player bullet must produce exactly one soldier impact");
    const auto* armour=impactSound({{},38,23});
    require(armour && armour->clips.size()==6 && armour->clips[0].referenceDistance==6 &&
            !impactSound({{},-1,23}),"Armour contact bank or silent unbound material changed");
    require(std::abs(s.encounter.enemies().front().health-(100-damage))<.01f,"Bullet damage changed when the weapon was holstered");
    const auto previousKit=s.equipment.selectedKit();
    s.equipment.selectKit(4);s.equipment.equip(2);
    WorldPoint skyMuzzle{0,75,0},up{0,1,0};
    advanceWeapon(.01f,false,false,skyMuzzle,skyMuzzle,up);
    require(advanceWeapon(.01f,true,false,skyMuzzle,skyMuzzle,up).shot,"Engineer shotgun did not fire");
    require(s.bullets.size()==8 && s.weapon().ammo==s.weapon().definition.capacity-1,
            "Shotgun must issue eight projectiles for one shell");
    float spread=0;
    for(const auto& pellet:s.bullets){
        const auto dir=obf2::normalize(pellet.velocity);
        require(dir.y>=std::cos(3.f*.01745329252f)-.00001f,"Pellet outside authored spread");
        spread=std::max(spread,obf2::length(dir-obf2::normalize(s.bullets.front().velocity)));
    }
    require(spread>.001f,"Shotgun pellets all followed one line");
    s.equipment.selectKit(previousKit);
    startEncounter();
    for(int i=0;i<18000&&s.encounter.alive();i++){
        advanceWeapon(1.f/72,false,false,{},{},{});advanceEncounter(1.f/72,{0,1.65f,0});
    }
    require(!s.encounter.alive()&&s.encounter.health()==0,"Original map blocks all return fire");
    require(!advanceWeapon(.05f,true,false,{},{},{0,0,-1}).shot,"Dead player still fires");
    startEncounter();require(s.encounter.health()==100&&s.weapon().ammo==30,"Full respawn after death");
    pause();auto hp=s.encounter.health();auto timer=s.encounter.timer();for(int i=0;i<500;i++){pause();pauseWeapon();}
    require(s.encounter.health()==hp&&s.encounter.timer()==timer,"Paused simulation changed health/countdown");
    for(int round=0;round<100;round++){startEncounter();for(int i=0;i<4;i++){advance(.03f,.5f,.2f,0,false,false);advanceWeapon(.02f,false,false,{},{},{});}reset();require(s.encounter.health()==100&&s.weapon().ammo==30&&s.bullets.empty(),"Repeated restart left stale state");}
    for(int i=0;i<5000;i++){advance(1.f/72,std::sin(i*.013f),std::cos(i*.017f),i*.002f,i%600==0,i%200<70);auto p=renderedFeet();require(std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::abs(p.x)<=141&&std::abs(p.z)<=141,"Movement soak invalid state");}
    pause();auto before=renderedFeet();pause();auto after=renderedFeet();require(before.x==after.x&&before.y==after.y&&before.z==after.z,"Pause changes player position");
    const unsigned beforeSupply=checks;
    const WorldPoint hand{0,1.4f,0},forward{0,0,-1};
    for(const auto kind:{ItemKind::Medkit,ItemKind::Ammokit}){
        reset();
        const bool medic=kind==ItemKind::Medkit;
        require(selectKit(medic?5:3),"Supply kit missing");
        int bagSlot=0;
        while(bagSlot<7 && (!s.equipment.inSlot(bagSlot)||s.equipment.inSlot(bagSlot)->definition.kind!=kind))++bagSlot;
        require(bagSlot<7,"Supply bag absent from native kit");
        if(medic){
            s.encounter.start();
            for(int i=0;i<2000 && s.encounter.health()==100;i++)
                s.encounter.advance(.05f,s.origin,1.65f,[](auto,auto){return true;});
            require(s.encounter.health()>0 && s.encounter.health()<100,"Medic injury setup failed");
        }else{
            s.weapon().spareMagazines=0;
            s.weapon().ammo=3;
        }
        BodySlots slots;slots.update({0,1.65f,0},0,.05f,true);
        require(s.equipment.equip(slots.hover(slots.anchor(bagSlot),s.equipment)),"Cannot draw the bag from its body slot");
        const auto& def=s.weapon().definition;
        require(def.kind==kind && def.supplyBag() && !def.abilityIcon.empty() && s.hud.texture(def.abilityIcon).has_value(),"Wrong bag or missing original ability icon");
        auto use=[&](bool trigger){return advanceWeapon(.05f,trigger,false,hand,hand,forward);};
        float initialHealth=s.encounter.health();
        for(int i=0;i<(medic?10:100);i++){use(false);s.advanceBags(.05f,s.origin,1.65f);}
        if(medic)require(std::abs(s.encounter.health()-initialHealth-.5f*def.abilityStrength)<.001f,"Held medkit healing rate");
        else require(s.equipment.inSlot(2)->ammo==3 && s.equipment.inSlot(2)->spareMagazines>0,"Held ammo bag must replenish reserves only");
        require(abilityCharge()<1 && abilityCharge()>def.abilityCost,"Held use did not consume charge");
        for(int i=0;i<10;i++)updateHud(.05f,hand,0);
        require(s.hud.manager().variables()["AbilityBarShow"] && s.hud.manager().values()["AbilityBar"]==abilityCharge() && s.hud.manager().strings()["AbilityIconPath"]==def.abilityIcon,"Original supply HUD disagrees with held item");
        require(std::any_of(s.hud.pieces().begin(),s.hud.pieces().end(),[&](const auto* piece){
            if(piece->tint.a<=0)return false;
            for(const auto& range:piece->geometry.ranges)
                if(range.indexCount && (range.maps.empty()?piece->texture:range.maps.front())==def.abilityIcon)return true;
            return false;
        }),"Original ability icon missing from drawn HUD");
        const float beforeThrow=abilityCharge();
        require(use(true).shot && s.bags.size()==1 && s.bags.front().model==def.model,"Throw did not deploy original bag");
        require(std::abs(abilityCharge()-(beforeThrow-def.abilityCost))<.0001f && s.bullets.empty() && s.visuals.empty(),"Bag created a bullet or used the wrong charge");
        pauseWeapon();
        auto released=s.bags.front().position;
        s.advanceBags(.05f,s.origin,1.65f);
        require(s.bags.size()==1 && obf2::length(s.bags.front().position-released)>.1f,"Bag vanished or failed to move on release");
        if(medic){
            require(s.bags.front().armRemaining>0,"Dropped medkit skipped its arming delay");
            s.bags.front().ownerCanCollect=true;
            auto follow=s.bags.front().position-obf2::Vec3f{0,.2f,0};
            s.advanceBags(.01f,follow,1.65f);
            require(s.bags.size()==1,"Unarmed medkit accepted a pickup");
        }
        s.equipment.stow();updateHud(.05f,hand,0);
        require(!s.hud.manager().variables()["AbilityBarShow"],"Stowed bag left its ability HUD visible");
        for(int i=0;i<120;i++)s.advanceBags(.05f,s.origin+obf2::Vec3f{50,0,0},1.65f);
        require(s.bags.size()==1 && s.bags.front().resting && s.bags.front().armRemaining==0,"Bag failed to settle on Karkand");
        require(abilityCharge()>beforeThrow-def.abilityCost,"Stowed kit failed to recharge");
        const auto besideBag=s.bags.front().position-obf2::Vec3f{0,.025f,0};
        s.advanceBags(.05f,besideBag,1.65f);
        require(s.bags.empty(),"Eligible player could not pick up bag");
        if(medic)require(s.encounter.health()==s.encounter.maximumHealth(),"Dropped medkit failed to heal");
        else require(s.equipment.inSlot(2)->spareMagazines==s.equipment.inSlot(2)->definition.startingReserves() && s.equipment.inSlot(2)->ammo==3,"Dropped ammo bag failed to restore reserves independently of magazine");
        require(s.equipment.equip(bagSlot),"Could not re-equip bag");
        s.weapon().reset();s.abilityCharge=0;use(false);
        require(!use(true).shot && s.bags.empty() && s.weapon().ammo==def.capacity,"Insufficient charge consumed a bag");
        s.abilityCharge=1;use(false);require(use(true).shot,"Charged bag refused fresh input");
        pauseWeapon();
        for(int i=0;i<120;i++)s.advanceBags(.05f,s.origin+obf2::Vec3f{50,0,0},1.65f);
        require(s.bags.size()==1,"Unattended bag vanished");
        s.advanceBags(.05f,s.bags.front().position-obf2::Vec3f{0,.025f,0},1.65f);
        require(s.bags.size()==1,"Full player wasted a pickup");
        // Identify the oldest instance and fill the native per-player limit.
        s.bags.front().life=1;
        for(int i=0;i<def.maxPlaced;i++){
            s.abilityCharge=1;s.weapon().reset();use(false);
            require(use(true).shot,"Repeated bag throw failed");
        }
        require(s.bags.size()==size_t(def.maxPlaced) && s.bags.front().life>1,"Placement limit failed to replace oldest bag");
        s.bags.front().life=.01f;
        s.advanceBags(.05f,s.origin,1.65f);
        require(s.bags.size()==size_t(def.maxPlaced-1),"Expired bag remained in the world");
    }
    reset();
    require(s.bags.empty() && abilityCharge()==1,"Reset carried equipment over to the next round");
    for(const auto kind:{ItemKind::Medkit,ItemKind::Ammokit}){
        beginRound();
        const bool medic=kind==ItemKind::Medkit;
        require(deploy({2,medic?5:3,503},reason),"Team supply deployment failed");
        int slot=0;
        while(slot<7 && (!s.equipment.inSlot(slot) || s.equipment.inSlot(slot)->definition.kind!=kind))++slot;
        require(slot<7 && s.equipment.equip(slot),"Cannot equip native team supply bag");
        const auto& def=s.weapon().definition;
        const auto feet=s.body.position;
        const auto palm=toRender(feet+obf2::Vec3f{0,.85f,0});
        std::vector<Enemy> roster(6);
        for(auto& actor:roster){
            actor.team=2;actor.kit=2;actor.feet=feet;actor.health=75;
            if(medic)actor.cooldown=actor.think=60;
        }
        roster[0].team=1;roster[0].feet.z-=2; // Within the held radius, outside the pickup radius.
        roster[1].health=0;               // A bag cannot revive a downed ally.
        roster[2].feet.x+=.25f;           // Inside held and dropped radii.
        roster[3].feet.x+=2.5f;           // Only inside the held radius.
        roster[4].feet.x+=def.abilityRadius+1;
        roster[5].team=1;roster[5].feet.z+=30;
        s.encounter.startConquest(roster,s.kitWeapons);
        const auto& actors=s.encounter.enemies();
        std::array<unsigned,2> reloadCues{},deployCues{},interrupted{};
        double simulatedTime=0,reloadEnd=0;
        int reloadingSlot=-1;
        auto fireAtRange=[&](int frames){
            for(int frame=0;frame<frames;++frame){
                auto events=s.encounter.advanceConquest(.05f,feet,1.65f,false,
                    [](auto a,auto b){return obf2::length(a-b)>15;},
                    [](auto,int){return std::vector<obf2::Vec3f>{};},0,
                    [](const Enemy& actor){return std::pair{1,actor.feet};},[](auto,auto){return MaterialContact{0.f};});
                simulatedTime+=.05;
                for(const auto& cue:events.weaponCues)if(cue.team==1 && actors.size()==2){
                    if(cue.type==BotWeaponSound::Reload){
                        ++reloadCues.at(cue.slot);
                        reloadingSlot=cue.slot;
                        const auto& gun=s.kitWeapons[cue.team][cue.kit][cue.slot];
                        reloadEnd=simulatedTime+gun.reloadSeconds+gun.firstReloadExtra;
                    }
                    if(cue.type==BotWeaponSound::Deploy){
                        ++deployCues.at(cue.slot);
                        if(reloadingSlot>=0 && simulatedTime<reloadEnd)++interrupted.at(reloadingSlot);
                        reloadingSlot=-1;
                    }
                }
            }
        };
        if(!medic){
            // Exhaust the actual soldiers' authored stock through firing and reloads.
            fireAtRange(4800);
            auto retired=actors[2].shots;
            fireAtRange(200);
            require(retired>30 && actors[2].shots==retired,"Ammo fixture did not exhaust its BF2 loadout");
        }
        const unsigned initialShots=actors[2].shots,otherShots=actors[3].shots,farShots=actors[4].shots;
        auto use=[&](bool trigger){return advanceWeapon(.05f,trigger,false,palm,palm,{0,-1,0});};
        const int frames=medic?20:100;
        if(medic){
            for(int i=0;i<frames/4;++i){use(false);advanceEncounter(.2f,palm);}
        }else{
            for(int i=0;i<frames;++i){use(false);s.advanceBags(.05f,feet,1.65f);}
        }
        require(std::abs(abilityCharge()-(1-frames*.05f*def.abilityDrain))<.001f,
                "Active held team supply consumed incorrect charge");
        if(medic){
            const float expected=75+def.abilityStrength*frames*.05f;
            require(std::abs(actors[2].health-expected)<.001f && std::abs(actors[3].health-expected)<.001f &&
                    actors[0].health==75 && actors[1].health==0 && actors[4].health==75,
                    "Held medkit picked the wrong recipients or healing rate");
            std::printf("HELD MEDIC seconds=%.2f initial=75 near=%.4f second=%.4f far=%.4f hostile=%.4f down=%.4f\n",
                        frames*.05f,actors[2].health,actors[3].health,actors[4].health,actors[0].health,actors[1].health);
        }else{
            fireAtRange(2400);
            require(actors[2].shots>initialShots && actors[3].shots>otherShots && actors[4].shots==farShots,
                    "Held ammunition failed to reach both nearby allies or reached a distant ally");
        }
        auto beforePickup=actors[2].shots,othersBefore=actors[3].shots;
        require(use(true).shot && s.bags.size()==1,"Team supply bag did not leave the player's hand");
        pauseWeapon();
        require(commitSuicide({2,medic?5:3,503}),"Cannot test bag persistence after owner death");
        for(int i=0;i<120 && !s.bags.empty();++i)s.advanceBags(.05f,feet,1.65f);
        require(s.bags.empty() && !s.encounter.alive() && actors[1].health==0,"Living ally failed to collect a deployed bag");
        if(medic){
            require(actors[2].health==100 && actors[0].health==75 && actors[3].health<100,
                    "Dropped medkit failed to heal exactly one eligible recipient");
            std::printf("PICKUP MEDIC near=%.4f second=%.4f far=%.4f hostile=%.4f down=%.4f\n",
                        actors[2].health,actors[3].health,actors[4].health,actors[0].health,actors[1].health);
        }else{
            fireAtRange(4800);
            unsigned expectedReserve=0,expectedStock=0;
            const float range=obf2::length(actors[5].feet+obf2::Vec3f{0,1.1f,0}-actors[2].feet-obf2::Vec3f{0,1.4f,0});
            for(const auto& gun:s.kitWeapons[2][2]){
                if(range<gun.aiMinRange || range>gun.aiMaxRange)continue;
                expectedStock+=gun.capacity*gun.magazines;
                expectedReserve+=gun.capacity*gun.magazines;
                std::printf("ALLY AMMO %s capacity=%d magazines=%d\n",gun.name.c_str(),gun.capacity,gun.magazines);
            }
            std::printf("TEAM AMMO seconds=%.2f initial=%u held=%u second=%u distant=%u pickup=%u\n",
                        frames*.05f,initialShots,beforePickup-initialShots,othersBefore-otherShots,
                        actors[4].shots-farShots,actors[2].shots-beforePickup);
            require(initialShots==expectedStock && actors[2].shots-beforePickup==expectedReserve &&
                    actors[3].shots==othersBefore && actors[4].shots==farShots,
                    "Dropped ammo did not restore one ally's original reserves");
        }
        std::printf("TEAM SUPPLY %s radius=%.3f strength=%.3f pickupRadius=%.3f pickupStrength=%.3f\n",
                    def.name.c_str(),def.abilityRadius,def.abilityStrength,def.triggerRadius,def.pickupStrength);
        beginRound();
        require(deploy({2,medic?5:3,503},reason) && s.equipment.equip(slot),"Opposing pickup deployment failed");
        std::vector<Enemy> opposition(2);
        opposition[0].team=1;opposition[0].kit=2;opposition[0].feet=s.body.position;opposition[0].health=75;
        opposition[1].team=2;opposition[1].kit=2;opposition[1].feet=s.body.position+obf2::Vec3f{0,0,30};
        s.encounter.startConquest(opposition,s.kitWeapons);
        if(!medic)fireAtRange(4800);
        const auto& collector=s.encounter.enemies().front();
        const auto spent=collector.shots;
        const auto release=toRender(s.body.position+obf2::Vec3f{0,.85f,0});
        for(int i=0;i<100;++i){
            advanceWeapon(.05f,false,false,release,release,{0,-1,0});
            s.advanceBags(.05f,s.body.position,1.65f);
        }
        if(!medic)fireAtRange(1200);
        require(collector.health==75 && collector.shots==spent && abilityCharge()==1,
                "Held ability reached an opposing soldier");
        require(advanceWeapon(.05f,true,false,release,release,{0,-1,0}).shot,"Opposing pickup throw failed");
        pauseWeapon();
        for(int i=0;i<120 && !s.bags.empty();++i)s.advanceBags(.05f,s.body.position,1.65f);
        require(s.bags.empty(),"A deployed supply bag was unavailable to the opposing soldier");
        if(!medic)fireAtRange(4800);
        std::printf("OPPOSING PICKUP %s initialHealth=75 health=%.4f originalShots=%u extraShots=%u\n",
                    medic?"MEDIC":"AMMO",collector.health,spent,collector.shots-spent);
        require(medic?collector.health==100:(spent>0 && collector.shots>spent),"Opposing pickup did not deliver supplies");
        if(!medic){
            std::printf("BOT RELOAD rifle=%u pistol=%u interruptedRifle=%u interruptedPistol=%u drawRifle=%u drawPistol=%u\n",
                        reloadCues[0],reloadCues[1],interrupted[0],interrupted[1],deployCues[0],deployCues[1]);
            require(reloadCues[0]-interrupted[0]==2*s.kitWeapons[1][2][0].magazines-1 &&
                    reloadCues[1]-interrupted[1]==2*s.kitWeapons[1][2][1].magazines-1 && deployCues[0]==1 && deployCues[1]==2,
                    "Bot item sounds disagree with ammunition used and weapon switches");
        }
    }
    WORLD_LOG("SUPPLY PASS %u assertions across Medic and Support",checks-beforeSupply);
    std::fflush(stdout);
    const auto beforeRound=checks;
    beginRound();
    const RoundRules rules=s.round.settings();
    require(s.round.flags().size()==4 && s.round.owner(501)==1 && s.round.owner(502)==1 &&
            s.round.owner(503)==2 && s.round.owner(504)==1,"Wrong Single Player Karkand flags");
    require(s.encounter.enemies().size()==15,"Incorrect infantry roster");
    int live[3]{};
    for(const auto& bot:s.encounter.enemies())if(bot.health>0)++live[bot.team];
    WORLD_LOG("ROUND initial US=%d MEC=%d botSites=%zu alive=%d/%d",s.round.tickets(2),s.round.tickets(1),s.botSites.size(),live[2],live[1]);
    for(const auto& cp:s.round.flags())if(!cp.definition().unableToChangeTeam){
        int reached[3]{};
        for(const auto& a:s.encounter.enemies())if(a.health>0 && !s.roundNav.route(a.feet,cp.definition().id).empty())++reached[a.team];
        WORLD_LOG("ROUND routes cp=%d US=%d MEC=%d",cp.definition().id,reached[2],reached[1]);
        require(reached[1]==live[1] && reached[2]==live[2],"Original infantry navigation does not connect the roster and flag");
    }
    std::fflush(stdout);
    require(live[1]>0 && live[2]>0,"No fielded soldiers");
    require(s.round.tickets(2)==rules.startingTickets[2] && s.round.tickets(1)==rules.startingTickets[1],"Starting ticket totals");
    ConquestRound isolated;
    isolated.configure(s.gameplay,rules);isolated.start();
    auto flag=[&](int id)->const CaptureObjective&{
        for(const auto& flag:isolated.flags())if(flag.definition().id==id)return flag;
        throw std::runtime_error("Missing expected flag");
    };
    auto ticks=[&](float seconds,obf2::Vec3f pos,bool active,const std::vector<Enemy>& actors){
        for(int i=0;i<int(std::round(seconds*20));i++)isolated.advance(.05f,pos,active,actors);
    };
    ticks(60,{},false,{});
    require(isolated.tickets(2)==rules.startingTickets[2]-int(rules.bleedPerMinute[2]*1.02) && isolated.tickets(1)==rules.startingTickets[1],"Initial Karkand ticket bleed");
    Enemy defender;const auto hotel=flag(501).definition();defender.feet=hotel.position;
    ticks(3,hotel.position,true,{defender});
    require(flag(501).contested() && flag(501).progress()==1,"Even presence must hold flag");
    ticks(hotel.timeToLoseControl+.1f,hotel.position,true,{});
    require(isolated.owner(501)==0 && flag(501).progress()<.02f,"Hotel neutralisation timing");
    const auto heldTickets=isolated.tickets(2);
    ticks(hotel.timeToGetControl+.1f,hotel.position,true,{});
    require(isolated.owner(501)==2 && isolated.tickets(2)==heldTickets,"Hotel capture or bleed cessation");
    ticks(hotel.timeToGetControl+hotel.timeToLoseControl+.2f,{},false,{defender});
    require(isolated.owner(501)==1,"MEC recapture");
    defender.feet={0,0,0};
    for(int id:{501,504,502}){
        const auto& cp=flag(id).definition();
        ticks(cp.timeToGetControl+cp.timeToLoseControl+.2f,cp.position,true,{defender});
        require(isolated.owner(id)==2,"Cannot secure Karkand flag");
    }
    int usBeforeDeath=isolated.tickets(2);
    isolated.playerDown();isolated.playerDown();
    ticks(rules.manDownSeconds-1,{},false,{defender});
    require(isolated.tickets(2)==usBeforeDeath && isolated.spawnSecondsLeft()==1,"Duplicate down or early death ticket");
    ticks(1.1f,{},false,{defender});ticks(1,{},false,{defender});
    require(isolated.tickets(2)==usBeforeDeath-1 && isolated.spawnSecondsLeft()==0,"One finalised death must cost exactly one ticket");
    int beforeBleed=isolated.tickets(1);
    ticks(10,{},false,{defender});
    require(isolated.tickets(1)==beforeBleed-int(rules.bleedPerMinute[1]*1.02/6),"MEC bleed with last survivor");
    defender.health=0;
    ticks(rules.manDownSeconds-.1f,{},false,{defender});
    require(!isolated.winner(),"A critically wounded last defender must not trigger final bleed before death");
    isolated.death(1);
    ticks(3,{},false,{defender});
    require(isolated.winner()==2 && isolated.tickets(1)==0,"Last MEC eliminated did not end round");
    isolated.start();for(int i=0;i<rules.startingTickets[2];++i)isolated.death(2);
    auto finalTickets=isolated.tickets(1);isolated.death(1);ticks(5,hotel.position,true,{});
    require(isolated.winner()==1 && isolated.tickets(1)==finalTickets && isolated.owner(501)==1,"US defeat or post-round mutation");
    // Exercise the same deployment, combat and countdown paths as the headset.
    require(deploy({2,5,503},reason),"Initial Karkand deployment rejected");
    for(int i=0;i<850;i++)s.round.advance(.05f,hotel.position,true,{});
    const auto beforeLife=deploymentSerial();
    int deathVoices=0;
    for(int i=0;i<1600 && s.encounter.alive();i++){
        auto living=std::find_if(s.encounter.enemies().begin(),s.encounter.enemies().end(),[](const auto& e){return e.team==1 && e.health>0;});
        if(living==s.encounter.enemies().end())break;
        s.body.position=living->feet;
        auto frame=advanceEncounter(.05f,toRender(s.body.position+obf2::Vec3f{0,1.65f,0}));
        for(const auto& event:frame.voices)if(event.local && event.type==SoldierVoice::Death){
            ++deathVoices;
            require(event.team==2 && event.kit==5 && soldierVoice(event).clips.size()==15,"Death voice selected another soldier");
        }
    }
    require(deathVoices==1,"Player down must emit one death voice");
    require(!s.encounter.alive() && s.round.spawnSecondsLeft()==int(std::ceil(rules.spawnSeconds)),"Downed player did not enter countdown");
    int afterDown=s.round.tickets(2);
    s.hud.showDeployment(false);updateHud(.015f,{0,1.65f,0},0);s.hud.showDeployment(false);
    const auto spawnText=s.hud.manager().strings()["SpawnInfoString"];
    require(spawnText.find(std::to_string(s.round.spawnSecondsLeft()))!=std::string::npos && spawnText.find("#TIME#")==std::string::npos,"Countdown absent from original HUD");
    require(s.hud.manager().strings()["FriendlyTicketsString"]==std::to_string(afterDown),"Deployment ticket string stale");
    require(awaitingSpawn(),"Previous friendly spawn was not retained");
    // Changing flags mid-countdown must invalidate the queued choice as soon as it goes neutral.
    require(s.round.owner(501)==2 && deploy({2,3,501},reason) && awaitingSpawn(),"Captured Hotel could not be selected");
    std::vector<Enemy> crowd(64);for(auto& soldier:crowd)soldier.feet=hotel.position;
    for(int i=0;i<8;++i)s.round.advance(.05f,hotel.position,false,crowd);
    require(s.round.owner(501)==0,"Hotel did not become neutral");
    advanceEncounter(.01f,toRender(s.body.position));
    require(!awaitingSpawn() && deploymentSerial()==beforeLife,"Lost spawn remained queued");
    require(deploy({2,3,503},reason) && awaitingSpawn() && deploymentSerial()==beforeLife,"Pressing Done bypassed countdown");
    const auto here=toRender(s.body.position+obf2::Vec3f{0,1.65f,0});
    for(int i=0;i<int(rules.spawnSeconds)-1;i++)advanceEncounter(1.f,here);
    require(awaitingSpawn() && !s.encounter.alive() && s.round.spawnSecondsLeft()==1,"Wall-clock respawn countdown drift");
    advanceEncounter(1.f,here);
    require(s.encounter.alive() && !awaitingSpawn() && deploymentSerial()==beforeLife+1 && s.equipment.kit().name==s.level.kits[2][3],"Queued deployment did not supply the chosen kit");
    auto* kitSoldier=s.registry.find(s.level.kitSoldiers[2][3]);
    require(kitSoldier && kitSoldier->number("SprintDissipationTime")==s.sprint.dissipationTime &&
            kitSoldier->number("SprintRecoverTime")==s.sprint.recoverTime,"Queued kit did not receive its original sprint settings");
    require(s.round.tickets(2)<afterDown,"Finalised death was never charged");
    s.hud.hideDeployment();
    // Let the actual sixteen-slot simulation play out with the player waiting to deploy.
    beginRound();
    int oldOwners[4]={1,1,2,1},ownershipChanges=0,elapsedSeconds=0;
    unsigned maxLives=0;float travelled=0;
    for(;elapsedSeconds<2400 && !s.round.winner();elapsedSeconds++){
        advanceEncounter(1.f,{0,1.65f,0});
        for(size_t i=0;i<4;i++){
            const int owner=s.round.owner(501+int(i));if(oldOwners[i]!=owner)++ownershipChanges;
            oldOwners[i]=owner;
        }
        for(const auto& e:s.encounter.enemies()){maxLives=std::max(maxLives,e.lifeId);travelled=std::max(travelled,e.walkDistance);}
        if(elapsedSeconds%120==0){std::fflush(stdout);WORLD_LOG("ROUND time=%d US=%d MEC=%d changes=%d lives=%u travelled=%.1f",elapsedSeconds,s.round.tickets(2),s.round.tickets(1),ownershipChanges,maxLives,travelled);std::fflush(stdout);}
    }
    require(s.round.winner() && !s.round.tickets(3-s.round.winner()),"Natural match did not finish");
    WORLD_LOG("ROUND finished t=%d winner=%d changes=%d respawns=%u movement=%.1f",elapsedSeconds,s.round.winner(),ownershipChanges,maxLives,travelled);
    require(ownershipChanges>=2 && maxLives>0 && travelled>10,"Bots did not fight, move and respawn");
    require(!deploy({2,5,503},reason),"Post-match spawn accepted");
    beginRound();require(s.round.winner()==0 && s.round.tickets(2)==rules.startingTickets[2] && s.round.owner(501)==1 && !awaitingSpawn(),"Round restart failed");
    WORLD_LOG("ROUND PASS %u assertions",checks-beforeRound);
    WORLD_LOG("OFFLINE PASS %u map/combat/reset/movement assertions; triangles=%zu",checks,s.projectiles.triangleCount());
}
