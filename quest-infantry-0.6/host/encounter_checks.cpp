#include "encounter.h"
#include "car_round_audio_check.h"
#include "footstep_checks.h"
#include "ground_vehicle_audio_check.h"
#include "vehicle_horn_round_check.h"
#include "helicopter_audio_check.h"
#include "moving_helicopter_audio_check.h"
#include "fixed_wing_audio_check.h"
#include "nearby_car_audio_check.h"
#include "weapon_state.h"
#include "bf2_world.h"
#include "navigation.h"
#include "objective.h"
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
using namespace obf2;
static unsigned checks=0;
void require(bool condition,const char* message){++checks;if(!condition)throw std::runtime_error(message);}
#include "soldier_hit_checks.h"
#include "soldier_surface_checks.h"
#include "bot_ground_checks.h"
#include "bot_footstep_checks.h"
#include "player_footstep_checks.h"
#include "minimap_checks.h"
#include "item_audio_checks.h"
#include "menu_sounds.h"
#include "menu_music_checks.h"
#include "driver_rig_checks.h"
#include "crew_wheel_check.h"
#include "manual_ammo_checks.h"
#include "inventory_cycle_checks.h"
static void checkTerrainImpacts(const std::filesystem::path& data,const LevelChoice& map,const char* input){
    std::ifstream scene(data/(std::string(map.stem)+".bfq"),std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing scene origin for terrain replay");
    Bf2World world;world.load(data.string(),origin,{},map);
    std::ifstream trials(input);
    require(bool(trials),"Missing native terrain samples");
    Vec3f point;int kit,blocked;unsigned index=0;
    while(trials>>point.x>>point.y>>point.z>>kit>>blocked){
        require(world.equipment().selectKit(kit),"Cannot select sample weapon");
        const auto& weapon=world.weapon().definition;
        auto hand=world.toRender(point+Vec3f{0,.04f,0});
        auto muzzle=blocked?world.toRender(point-Vec3f{0,.04f,0}):hand;
        world.advanceWeapon(.05f,false,false,hand,muzzle,{0,-1,0});
        auto frame=world.advanceWeapon(.05f,true,false,hand,muzzle,{0,-1,0});
        auto firstSurface=world.traceProjectile(point+Vec3f{0,.04f,0},point-Vec3f{0,.04f,0});
        require(frame.gunProjectileCreated==!(blocked&&firstSurface.hit),"Gun feedback must follow projectile creation at the muzzle");
        if(firstSurface.hit && !firstSurface.terrain && frame.impacts.empty()){
            require(frame.shot && !world.shotVisuals().empty() && world.shotVisuals().back().impact,
                    "Intervening geometry failed to stop the shot");
            std::cout<<"TERRAIN COVER "<<index++<<" "<<weapon.name<<" "<<weapon.projectileMaterial<<"\n";
            continue;
        }
        if(!frame.shot || frame.impacts.size()!=size_t(blocked?1:weapon.pellets))
            throw std::runtime_error("Missing or duplicate terrain impact at native sample "+std::to_string(index));
        const auto& first=frame.impacts.front();
        for(const auto& hit:frame.impacts)
            require(!hit.soldier && hit.surface==first.surface && hit.projectile==weapon.projectileMaterial &&
                    length(hit.point-point)<.025f,"Wrong terrain contact location or source");
        std::cout<<"TERRAIN SHOT "<<index<<" "<<weapon.name<<" "<<first.projectile<<" "<<first.surface<<" "<<frame.impacts.size();
        if(const auto* bank=world.impactSound(first))
            for(const auto& clip:bank->clips)std::cout<<" "<<clip.assetPath;
        std::cout<<"\n";
        ++index;
    }
    require(trials.eof() && index>0,"Invalid terrain trial file");
}
static void checkSoldierImpactSounds(const std::filesystem::path& data,const std::filesystem::path& pcm){
    std::ifstream scene(data/"karkand.bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing Karkand origin for impact replay");
    Bf2World world;world.load(data.string(),origin);
    SoldierDamageMaterials materials;materials.load((data/"materialManagerSettings.con").string());
    std::set<int> bodies;
    for(auto side:{"mec","us"})
        for(const auto& [name,profile]:readSoldierHitProfiles((data/(std::string(side)+"-medic.hitposes")).string()))
            for(const auto& bone:profile.bones)bodies.insert(bone.material);
    std::ofstream sink(pcm,std::ios::binary);
    std::map<std::string,const SoldierVoiceBank*> played;
    for(const auto& [pair,name]:materials.contactSounds()){
        if(!bodies.contains(pair.second))continue;
        const auto* bank=world.impactSound({{},pair.first,pair.second});
        require(bank && !bank->clips.empty(),"Missing runtime material sound");
        std::cout<<"IMPACT PAIR "<<pair.first<<" "<<pair.second<<" "<<name<<"\n";
        auto [it,added]=played.emplace(name,bank);
        require(it->second==bank,"Identical source template resolved to a different bank");
        if(!added)continue;
        for(const auto& clip:bank->clips){
            GameVoices mixer;
            mixer.play(clip,GameVoices::Group::World,clip.gainAt(4.5f),clip.spatial?.5f:0);
            auto frames=size_t(std::ceil(double(clip.samples.size()/clip.channels)*48000/(double(clip.rate)*clip.pitch)))+1;
            std::vector<float> stereo(frames*2);
            mixer.mix(stereo,48000);
            sink.write(reinterpret_cast<const char*>(stereo.data()),stereo.size()*sizeof(float));
            std::cout<<"IMPACT CLIP "<<name<<" "<<clip.assetPath<<" "<<frames<<"\n";
        }
    }
    sink.close();
    require(bool(sink),"Failed to write soldier impact audio");
}
static void checkMenuSounds(const char* directory,const char* output) {
    MenuSounds bank;bank.load(directory);
    GameVoices mixer;std::minstd_rand random{1};
    std::ofstream audio(output,std::ios::binary);
    require(!bank.play("unknown-menu-sound",mixer,random),"Unknown menu sound played");
    for(const auto& [name,cue]:bank.cues){
        require(cue.recordings.size()==1,"Expected one PC recording for this menu event");
        const auto& clip=bank.recordings.at(cue.recordings[0]);
        const size_t frames=std::ceil(double(clip.samples.size()/clip.channels)*48000/clip.rate)+2;
        std::vector<float> block(frames*2);
        mixer.reset();
        require(bank.play(name,mixer,random),"Original menu event failed to play");
        mixer.cancel(GameVoices::Group::World);mixer.cancel(GameVoices::Group::HeldItem);
        mixer.mix(block,48000);
        audio.write(reinterpret_cast<const char*>(block.data()),block.size()*sizeof(float));
        std::cout<<"MENU SOUND "<<name<<' '<<clip.assetPath<<' '<<cue.gain<<' '<<frames<<'\n';
        mixer.reset();bank.play(name,mixer,random);mixer.cancel(GameVoices::Group::Menu);
        std::array<float,2048> silent{};mixer.mix(silent,48000);
        require(std::all_of(silent.begin(),silent.end(),[](float x){return x==0;}),"Menu sound survived loss of audio focus");
    }
    require(bool(audio),"Unable to write menu mix");
}
static void checkRoundMapViews(Bf2World& world) {
    auto& hud=world.originalHud();
    const auto& markers=hud.manager().mapAssets();
    auto vehicle=std::find_if(markers.begin(),markers.end(),[](const auto& marker){return marker.size==16;});
    require(vehicle!=markers.end(),"No live vehicle marker in this round");
    auto showsVehicle=[&]{
        return std::any_of(hud.pieces().begin(),hud.pieces().end(),[&](const auto* piece){
            return piece->node && (piece->node->type==obf2::hud::NodeType::Map ||
                   piece->node->type==obf2::hud::NodeType::MiniMap) &&
                   piece->texture==vehicle->texture && !piece->geometry.indices.empty();
        });
    };
    auto eye=world.toRender({vehicle->worldX,0,vehicle->worldZ});
    hud.hideDeployment();
    for(int frame=0;frame<30;++frame)world.updateHud(.05f,eye,0);
    require(showsVehicle(),"Combat minimap lost the live vehicle at the camera");
    hud.showDeployment(false);
    require(showsVehicle(),"Native spawn map lost live vehicle geometry");
    hud.hideDeployment();
}
static void checkAmbientMixer(){
    PcmClip track;track.channels=2;track.rate=24000;track.samples={1,-1,.5f,-.5f};
    double cursor=1.5;std::array<float,8> stereo{};
    mixAmbientLoop(track,cursor,.5f,48000,stereo);
    require(stereo==std::array<float,8>{.375f,-.375f,.5f,-.5f,.375f,-.375f,.25f,-.25f} &&
            cursor==1.5,"Ambient loop seam, gain or stereo channels differ");
}
#include "room_follow_checks.inc"
int main(int argc,char** argv)try{
 if(argc==4 && std::string(argv[1])=="--footstep-reference"){
    checkFootstepReference(argv[2],argv[3]);return 0;
 }
 if(argc==4 && std::string(argv[1])=="--footstep-envelope"){
    checkFootstepEnvelopes(argv[2],argv[3]);return 0;
 }
 if(argc==4 && std::string_view(argv[2])=="--jet-boost"){
    const auto* map=preparedLevel(argv[3]);
    require(map && std::string_view(map->stem)=="operation_clean_sweep","Jet boost replay requires original Clean Sweep");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing original jet runway scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    world.runJetFlightChecks({},true);return 0;
 }
 const bool groundRoute=argc>=3 && (std::string_view(argv[2])=="--ground-route" || std::string_view(argv[2])=="--ground-route-state");
 if(argc==7 && std::string(argv[2])=="--placed-ambient-pcm"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown placed ambience map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing placed ambience scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    const auto& combined=world.mapAmbience();
    MapAmbience isolated;isolated.effects=combined.effects;isolated.placed=combined.placed;
    MapAmbientPlayer player,combinedPlayer,regionalPlayer;player.configure(&isolated);combinedPlayer.configure(&combined);
    auto regional=combined;regional.placed.clear();regionalPlayer.configure(&regional);
    std::ifstream route(argv[4]);std::ofstream pcm(argv[5],std::ios::binary),manifest(argv[6]);
    require(bool(route)&&bool(pcm)&&bool(manifest)&&!isolated.placed.empty(),"No original placed sound or output");
    manifest<<std::setprecision(9);
    manifest<<"regions "<<combined.regions.size()<<" tracks "<<combined.tracks.size()<<"\n";
    for(const auto& source:isolated.placed){
        const auto& clip=isolated.effects.at(source.track);
        manifest<<clip.assetPath<<" "<<source.position.x<<" "<<source.position.y<<" "<<source.position.z<<" "
                <<clip.rate<<" "<<clip.volume<<" "<<clip.pitch<<" "<<clip.referenceDistance<<" "<<clip.rolloff<<"\n";
    }
    int active,frames;obf2::Vec3f listener,right;
    while(route>>active>>frames>>listener.x>>listener.y>>listener.z>>right.x>>right.y>>right.z){
        require(frames>0 && frames<480000,"Invalid ambient PCM frame count");
        for(MapAmbientPlayer* bus:{&player,&combinedPlayer,&regionalPlayer}){
            if(active)bus->listener(listener,right);else bus->mute();
        }
        std::vector<float> stereo(2*frames),full(2*frames),regions(2*frames);
        player.mix(48000,stereo);combinedPlayer.mix(48000,full);regionalPlayer.mix(48000,regions);
        for(size_t i=0;i<full.size();++i)require(std::abs(full[i]-stereo[i]-regions[i])<2e-6f,
            "Spatial loop and regional ambience disagree with ordinary combined playback");
        pcm.write(reinterpret_cast<const char*>(stereo.data()),stereo.size()*sizeof(float));
    }
    return 0;
 }
 if(argc==7 && std::string(argv[2])=="--ambient-pcm"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown ambient fade map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing ambient fade scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    // The regional fade oracle measures the original Sound.addTrigger bus.
    auto bank=world.mapAmbience();bank.placed.clear();MapAmbientPlayer player;player.configure(&bank);
    std::ifstream samples(argv[4]);std::ofstream pcm(argv[5],std::ios::binary);
    require(bool(samples)&&bool(pcm),"Missing ambient replay input or output");
    const int rate=std::stoi(argv[6]);require(rate>=22050 && rate<=96000,"Unsupported replay rate");
    std::array<float,2*317> buffer{};GameVoices voices;MenuMusic music;
    std::string expected;obf2::Vec3f point,last;size_t tick=0;
    while(samples>>point.x>>point.y>>point.z>>expected){
        const auto* region=bank.select(point);
        require((region?region->name:std::string("-"))==expected,"Ambient capture disagrees with stock trigger");
        player.listener(point);last=point;
        const size_t end=((tick+1)*rate+29)/30,begin=(tick*rate+29)/30;
        for(size_t offset=begin;offset<end;){
            const size_t n=std::min(end-offset,buffer.size()/2);
            auto block=std::span(buffer).first(n*2);
            mixGameOutput(block,rate,voices,music,&player,1.f);
            pcm.write(reinterpret_cast<char*>(block.data()),std::streamsize(block.size_bytes()));
            offset+=n;
        }
        ++tick;
    }
    require(samples.eof() && pcm.good() && tick>0,"Incomplete ambient PCM replay");
    player.mute();player.listener(last); // A focus loss and reacquisition between audio callbacks.
    mixGameOutput(buffer,rate,voices,music,&player,1.f);
    require(std::all_of(buffer.begin(),buffer.end(),[](float v){return v==0;}),"Ambience continued the old recording after a focus reset");
    std::printf("Captured %zu PC ambient ticks at %d Hz\n",tick,rate);return 0;
 }
 if(argc==5 && std::string(argv[2])=="--ambient-selection"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown ambient replay map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing ambient replay scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    const auto& ambience=world.mapAmbience();
    std::ifstream samples(argv[4]);require(bool(samples),"Missing PC ambient selections");
    obf2::Vec3f point;std::string expected;
    std::vector<float> gains(ambience.tracks.size());
    size_t count=0;
    while(samples>>point.x>>point.y>>point.z>>expected){
        const auto* region=ambience.select(point);
        require((region?region->name:std::string("-"))==expected,"Ambient source differs from original PC selection");
        ambience.gains(point,gains);
        for(size_t i=0;i<gains.size();++i)
            require(gains[i]==(region && region->track==i?region->volume:0.f),"Competing ambient recording audible");
        ++count;
    }
    require(samples.eof() && count>0,"Incomplete PC ambient selections");
    std::printf("Compared %zu original ambient selections on %s\n",count,argv[3]);return 0;
 }
 if(argc==6 && std::string(argv[2])=="--ground-vehicle-audio"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown ground vehicle audio test map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing ground vehicle audio scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    checkGroundVehicleSound(world,{origin.x,origin.y,origin.z},argv[4],argv[5]);return 0;
 }
 if(argc==3 && std::string(argv[1])=="--foot-surface-native"){
    checkSoldierSurfaceGates(argv[2]);return 0;
 }
 if(argc==5 && (std::string(argv[2])=="--foot-surfaces" || std::string(argv[2])=="--deployed-foot-surfaces")){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown soldier surface map");
    checkSoldierSurfaceWalk(argv[1],*map,argv[4],std::string(argv[2])=="--deployed-foot-surfaces");return 0;
 }
 if(argc==5 && (std::string(argv[2])=="--bot-footsteps" || std::string(argv[2])=="--bot-shore-footsteps")){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown bot footsteps map");
    checkBotFootsteps(argv[1],*map,argv[4],std::string(argv[2])=="--bot-shore-footsteps");return 0;
 }
 if((argc==4 || argc==5) && std::string(argv[2])=="--bot-round"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown bot round map");
    checkBotConquest(argv[1],*map,argc==5?argv[4]:nullptr);return 0;
 }
 if(argc==5 && std::string(argv[2])=="--bot-ground"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown bot map");
    checkBotGround(argv[1],*map,argv[4]);return 0;
 }
 if(argc==5 && std::string(argv[2])=="--player-swim"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown swim map");
    checkPlayerSwim(argv[1],*map,argv[4]);return 0;
 }
 if(argc==5 && (std::string(argv[2])=="--player-footsteps" || std::string(argv[2])=="--player-posture-footsteps")){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown original footstep map");
    checkPlayerFootsteps(argv[1],*map,argv[4],std::string(argv[2])=="--player-posture-footsteps");return 0;
 }
 if(argc==5 && std::string(argv[2])=="--jet-audio"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown jet audio test map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing jet audio scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    checkFixedWingAudio(world,{origin.x,origin.y,origin.z},argv[4]);return 0;
 }
 if((argc==5 && std::string(argv[2])=="--helicopter-flight-audio") || (argc==6 && std::string(argv[2])=="--helicopter-pcm") || (argc==4 && std::string(argv[2])=="--helicopter-audio")){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown helicopter test map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing helicopter test scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    if(argc==5)checkMovingHelicopterSound(world,{origin.x,origin.y,origin.z},argv[4]);
    else checkHelicopterAudio(world,argc==6?argv[4]:nullptr,argc==6?argv[5]:nullptr);return 0;
 }
 if(argc==4 && std::string(argv[2])=="--inventory-cycle"){checkInventoryCycle(argv[1],argv[3]);return 0;}
 if(argc==3 && std::string(argv[2])=="--room-follow"){checkRoomFollow(argv[1]);return 0;}
 if(argc==3 && std::string(argv[2])=="--manual-ammo"){
    std::ifstream scene(std::string(argv[1])+"/karkand.bfq",std::ios::binary);WorldPoint origin;
    scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));require(bool(scene),"Missing scene origin");
    Bf2World world;world.load(argv[1],origin);checkManualAmmo(world.equipment());return 0;
 }
 if(argc==4 && std::string(argv[2])=="--steering-wheel"){printDriverRigs(argv[1],argv[3]);return 0;}
 if(argc==3 && std::string(argv[2])=="--driver-rigs"){printDriverRigs(argv[1]);return 0;}
 if(argc==5 && std::string(argv[2])=="--gunner-optics"){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown gunner optics map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing gunner optics scene");
    Bf2World world;world.load(argv[1],origin,{},*map);
    if(obf2::normalizeAssetPath(argv[3])=="songhua_stalemate")world.runSonghuaFlightChecks(true,{},argv[4]);
    else world.runCapturedHelicopterChecks(true,{},argv[4]);
    return 0;
 }
 if((argc==4 || (argc==6 && std::string(argv[2])=="--rib-drive") || (argc==5 && std::string(argv[2])=="--jet-sortie") || ((argc==5 || argc==7) && groundRoute) || (argc==5 && std::string(argv[2])=="--vehicle-seats")) && (std::string(argv[2])=="--vehicle-child-contact" || std::string(argv[2])=="--vegetation-drive" || (std::string(argv[2])=="--jet-flight" || (argc==5 && std::string(argv[2])=="--jet-sortie")) || std::string(argv[2])=="--dalian-crew-flight" || std::string(argv[2])=="--dalian-flight" || std::string(argv[2])=="--zatar-crew-flight" || std::string(argv[2])=="--dragon-crew-flight" || std::string(argv[2])=="--dragon-flight" || std::string(argv[2])=="--daqing-crew-flight" || std::string(argv[2])=="--songhua-crew-flight" || std::string(argv[2])=="--smoke-flight" || std::string(argv[2])=="--smoke-crew-flight" || std::string(argv[2])=="--songhua-flight" || std::string(argv[2])=="--daqing-flight" || std::string(argv[2])=="--zatar-flight" || std::string(argv[2])=="--helicopter-flight" || std::string(argv[2])=="--helicopter-crew-flight" || std::string(argv[2])=="--vehicle-heightmap" || std::string(argv[2])=="--vehicle-seats" || std::string(argv[2])=="--ground-drive" || groundRoute || std::string(argv[2])=="--rollover" || std::string(argv[2])=="--mec-buggy-drive" || std::string(argv[2])=="--faav-drive" || std::string(argv[2])=="--rib-drive" || std::string(argv[2])=="--vodnik-drive" || std::string(argv[2])=="--vodnik-route" || std::string(argv[2])=="--ground-audio" || std::string(argv[2])=="--horn-audio" || std::string(argv[2])=="--nearby-car-audio")){
    const auto* map=preparedLevel(argv[3]);require(map,"Unknown seat test map");
    std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
    WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
    require(bool(scene),"Missing seat test scene");
    Bf2World world;world.load(argv[1],origin,{},*map);if(std::string(argv[2])=="--ground-audio")checkCarRoundAudio(world);
    else if(std::string(argv[2])=="--vehicle-heightmap")world.runVehicleHeightmapChecks();
    else if(std::string(argv[2])=="--vehicle-child-contact")world.runVehicleChildContactChecks();
    else if(std::string(argv[2])=="--vegetation-drive")world.runVegetationDriveChecks();
    else if(std::string(argv[2])=="--nearby-car-audio")checkNearbyCarAudio(world);
    else if(std::string(argv[2])=="--horn-audio")checkHornRound(world);
    else if(std::string(argv[2])=="--helicopter-flight" || std::string(argv[2])=="--helicopter-crew-flight")world.runHelicopterFlightChecks(std::string(argv[2])=="--helicopter-crew-flight");
    else if(std::string(argv[2])=="--jet-sortie")world.runJetFlightChecks(argv[4]);
    else if(std::string(argv[2])=="--jet-flight")world.runJetFlightChecks();
    else if(std::string(argv[2])=="--zatar-crew-flight" || std::string(argv[2])=="--dalian-crew-flight")world.runCapturedHelicopterChecks(true);
    else if(std::string(argv[2])=="--daqing-crew-flight" || std::string(argv[2])=="--dragon-crew-flight")world.runBaseHelicopterChecks(true);
    else if(std::string(argv[2])=="--smoke-flight" || std::string(argv[2])=="--smoke-crew-flight")world.runSmokeFlightChecks(std::string(argv[2])=="--smoke-crew-flight");
    else if(std::string(argv[2])=="--songhua-crew-flight" || std::string(argv[2])=="--songhua-flight")world.runSonghuaFlightChecks(std::string(argv[2])=="--songhua-crew-flight");
    else if(std::string(argv[2])=="--daqing-flight" || std::string(argv[2])=="--dragon-flight")world.runBaseHelicopterChecks();
    else if(std::string(argv[2])=="--zatar-flight" || std::string(argv[2])=="--dalian-flight")world.runCapturedHelicopterChecks();
    else if(std::string(argv[2])=="--faav-drive")world.runLightBuggyChecks(true);
    else if(std::string(argv[2])=="--mec-buggy-drive")world.runLightBuggyChecks(false);
    else if(std::string(argv[2])=="--rib-drive")world.runBoatDriveChecks(argc==6?argv[4]:"",argc==6?std::stoi(argv[5]):0);
    else if(std::string(argv[2])=="--vodnik-drive")world.runVodnikDriveChecks();
    else if(std::string(argv[2])=="--rollover")world.runHumveeRolloverChecks();
    else if(std::string(argv[2])=="--ground-drive")world.runGroundDriveChecks();
    else if(groundRoute || std::string(argv[2])=="--vodnik-route"){
        const auto model=argc>=5?argv[4]:(std::string(argv[2])=="--vodnik-route"?"jep_vodnik":"usjep_hmmwv");
        const auto driver=argc==7?world.boardGroundCarForChecks(model,argv[5],std::stoi(argv[6])):world.boardGroundCarForChecks(model);
        float steer,throttle;
        unsigned tick=0;
        std::cout<<std::setprecision(10);
        const bool withState=std::string_view(argv[2])=="--ground-route-state";
        while(std::cin>>steer>>throttle){
            const auto& asset=world.roundAssets().at(driver);
            std::cout<<(withState?"ROUTE_STATE ":"ROUTE ")<<++tick<<' '<<asset.position.x<<' '<<asset.position.y<<' '<<asset.position.z
                     <<' '<<asset.rotation.x<<' '<<asset.rotation.y<<' '<<asset.rotation.z;
            if(withState){
                const auto velocity=world.occupiedVehicleVelocity();
                const auto engine=world.occupiedGroundEngine();
                require(bool(velocity) && bool(engine),"Ground route lost the driver or its engine");
                std::cout<<' '<<obf2::length(*velocity)<<' '<<engine->gear;
            }
            std::cout<<'\n';
            world.advanceGroundDrive(1.f/30.f,steer,throttle,false);
        }
        require(tick&&std::cin.eof(),"Incomplete driving route inputs");
    }
    else if(argc==5 && std::string(argv[2])=="--vehicle-seats"){
        CrewWheelCheck wheel(world,argv[4]);
        world.runVehicleChecks({},{},[&]{wheel.check();});
    }else world.runVehicleChecks();
    return 0;
 }
 if(argc==5 && std::string(argv[2])=="--terrain-impacts"){
    auto* map=preparedLevel(argv[3]);require(map,"Unknown terrain test map");
    checkTerrainImpacts(argv[1],*map,argv[4]);return 0;
 }
 if(argc==4 && std::string(argv[2])=="--soldier-impacts"){checkSoldierImpactSounds(argv[1],argv[3]);return 0;}
 if(argc==5 && std::string(argv[2])=="--menu-music"){checkMenuMusic(argv[1],argv[3],argv[4]);return 0;}
 if(argc==4 && std::string(argv[2])=="--item-audio"){checkItemAudio(argv[1],argv[3]);return 0;}
 if(argc==4 && std::string(argv[2])=="--menu-audio"){checkMenuSounds(argv[1],argv[3]);return 0;}
 checkAmbientMixer();
 checkSoldierVoiceEvents();
 if(argc>1 && (argc==2 || (argc==3 && std::string(argv[2])=="--soldier-hits"))){
    checkSoldierHits(argv[1]);
    if(argc==3)return 0;
 }
 if(argc==7){
  const auto* map=preparedLevel(argv[2]);
  require(map!=nullptr,"Map missing from game selection");
  std::ifstream scene(std::string(argv[1])+"/"+map->stem+".bfq",std::ios::binary);
  WorldPoint origin;scene.seekg(24);scene.read(reinterpret_cast<char*>(&origin),sizeof(origin));
  require(bool(scene),"Compiled scene origin missing");
  Bf2World world;world.load(argv[1],origin,{},*map);world.beginRound();
  checkMinimapHeading(world);
  checkRoundMapViews(world);
  checkMapInfantry(world,false,0,true);
  std::set<std::string> checkedIcons;
  for(const auto& icon:world.originalHud().manager().mapAssets()){
    if(checkedIcons.insert(icon.texture).second){
      auto decoded=world.originalHud().texture(icon.texture);
      require(decoded && decoded->width>1 && decoded->height>1 && !decoded->data.empty(),
              "Original map icon failed to decode from the standalone data");
    }
    std::printf("HUD ASSET %.3f %.3f %.0f %s\n",icon.worldX,icon.worldZ,icon.size,icon.texture.c_str());
  }
  const auto& ambient=world.mapAmbience();
  require(!ambient.regions.empty()&&!ambient.tracks.empty(),"Original ambient triggers missing");
  std::vector<float> levels(ambient.tracks.size());
  for(const auto& region:ambient.regions){
   require(region.contains(region.center),"Ambient trigger excludes its own centre");
   const auto* selected=ambient.select(region.center);
   ambient.gains(region.center,levels);
   require(selected && levels[selected->track]==selected->volume,"Ambient trigger selection lost its recording");
   std::printf("AMBIENT REGION %s %s %.6f %.6f %.6f %.6f %.6f %.6f\n",region.name.c_str(),
     ambient.tracks[region.track].assetPath.c_str(),region.center.x,region.center.y,region.center.z,
     region.minDistance,region.verticalRadius,region.volume);
  }
  ambient.gains({1000000,1000000,1000000},levels);
  require(std::all_of(levels.begin(),levels.end(),[](float value){return value==0;}),"Ambient sound leaked outside its map");
  for(const auto& clip:ambient.tracks){
   const size_t frames=clip.samples.size()/clip.channels;
   // Individual PC ambient recordings can be shorter than one second. The archive
        // comparison verifies the exact authored sample count and PCM probes.
        require(frames>0 && clip.rate>0,"Empty ambient recording");
   std::printf("AMBIENT TRACK %s %d %d %zu",clip.assetPath.c_str(),clip.channels,clip.rate,frames);
   for(size_t part:{1u,2u,3u})for(int ch=0;ch<clip.channels;ch++)
    std::printf(" %.8f",clip.samples[(frames*part/4)*clip.channels+ch]);
   std::putchar('\n');
  }
  const auto& round=world.round();
  for(const auto& asset:world.roundAssets()){
   const auto p=asset.position,r=asset.rotation;
   std::printf("SPAWN ASSET %d %d %s %.3f %.3f %.3f %.3f %.3f %.3f\n",
               asset.controlPoint,asset.team,asset.templateName.c_str(),p.x,p.y,p.z,r.x,r.y,r.z);
   if(asset.driver && !asset.driver->wheelName.empty())std::printf("SPAWN WHEEL %s %s\n",asset.templateName.c_str(),asset.driver->wheelName.c_str());
  }
  require(round.flags().size()==std::stoul(argv[3]),"Flag count differs from PC SP16");
  for(int team:{1,2})require(round.tickets(team)==std::stoi(argv[3+team]),"Starting tickets differ from PC SP16");
  std::string reason;bool deployed=false;
  for(const auto& flag:round.flags())if(flag.owner()==2 && world.deploy({2,5,flag.definition().id},reason)){deployed=true;break;}
  if(!deployed)throw std::runtime_error("No native US deployment: "+reason);
  checkMapInfantry(world,true,90,false);
  checkMapInfantry(world,true,-90,true);
  const auto& bots=world.encounter().enemies();
  require(bots.size()==15,"Incorrect SP16 roster size");
  for(int team:{1,2})for(int slot=0;slot<7;slot++)for(int weaponSlot:{0,1}){
   const auto& clip=world.botWeaponSound({BotWeaponSound::Fire,team,slot,weaponSlot,{}});
   require(!clip.samples.empty() && !clip.assetPath.empty(),"Missing bot weapon sample");
   std::cout<<"BOT SOUND "<<team<<" "<<slot<<" "<<weaponSlot<<" "<<clip.assetPath<<"\n";
  }
  for(int team:{1,2})require(std::any_of(bots.begin(),bots.end(),[team](const auto& bot){return bot.team==team && bot.health>0;}),"No active bots for a team at round start");
  std::vector<Vec3f> start;for(const auto& bot:bots)start.push_back(bot.feet);
  auto feet=world.renderedFeet();WorldPoint head{feet.x,feet.y+1.65f,feet.z};
  const bool fullRound=std::string_view(argv[6])=="full";
  const int steps=fullRound?400:std::stoi(argv[6]);
  for(int i=0;i<steps;i++)world.advanceEncounter(.05f,head);
  bool moved=false;for(size_t i=0;i<bots.size();i++)if(length(bots[i].feet-start[i])>1)moved=true;
  require(moved,"No bot advanced from its native spawn");
  checkMapInfantry(world,world.encounter().alive(),45,true);
  int seconds=0,changes=0;
  unsigned soldierContacts=0,audibleContacts=0,terrainContacts=0,audibleTerrain=0;
  if(fullRound){
   // Replay a fresh match from the normal briefing. The local slot spectates.
   world.beginRound();
   std::vector<int> owners;for(const auto& flag:round.flags())owners.push_back(flag.owner());
   for(;seconds<7200 && !round.winner();++seconds){
    auto frame=world.advanceEncounter(1.f,head);
    for(const auto& impact:frame.impacts){
     if(impact.soldier){
      ++soldierContacts;
      if(world.impactSound(impact))++audibleContacts;
     }else{
      ++terrainContacts;
      if(world.impactSound(impact))++audibleTerrain;
     }
    }
    const auto beforeChanges=changes;
    for(size_t i=0;i<owners.size();++i){
     int owner=round.flags()[i].owner();
     if(owner!=owners[i]){++changes;owners[i]=owner;}
    }
    if(changes!=beforeChanges)checkRoundMapViews(world);
   }
   if(!round.winner())throw std::runtime_error("Round still active after two simulated hours: "+std::to_string(round.tickets(1))+"/"+std::to_string(round.tickets(2))+" flags changed "+std::to_string(changes));
   require(round.tickets(3-round.winner())==0,"Round winner disagrees with tickets");
  }
  std::cout<<"MAP ROUND PASS "<<map->folder<<" flags="<<round.flags().size()<<" tickets="<<argv[4]<<"/"<<argv[5]<<" bots="<<bots.size();
  if(fullRound)std::cout<<" winner="<<round.winner()<<" seconds="<<seconds<<" ownershipChanges="<<changes
                        <<" soldierContacts="<<soldierContacts<<" audibleSoldierContacts="<<audibleContacts
                        <<" terrainContacts="<<terrainContacts<<" audibleTerrainContacts="<<audibleTerrain;
  std::cout<<'\n';
  world.reset();
  for(const auto& icon:world.originalHud().manager().mapAssets())
    std::printf("HUD FIXED %.3f %.3f %.0f %s\n",icon.worldX,icon.worldZ,icon.size,icon.texture.c_str());
  return 0;
 }
 GeneralOptions options;
 std::istringstream changed("0.7 0.6 0 0 1 0 0 1 0 4 0.5 15 1 12 34 56 204");
 require(options.read(changed)&&!options.autoReload()&&!options.reverseSelection()&&!options.rotateMinimap(),"Native general settings not accepted");
 require(std::abs(options.hudOpacity()-.3f)<.001f&&options.crosshair[1]==34,"Native transparency/color conversion");
 for(const auto& invalid:{"0.1", "nan 0 0 0 1 0 0 1 0 4 0.5 15 1 12 34 56 204", "0 0 0 0 1 0.5 0 1 0 4 0.5 15 1 12 34 56 204", "0 0 0 0 1 0 0 1 0 4 0.5 15 1 12 34 56 204 trailing"}){
  auto before=options.values;std::istringstream stream(invalid);require(!options.read(stream)&&options.values==before,"Malformed menu command partially applied");
 }
 WeaponState automatic;automatic.definition.capacity=2;automatic.definition.magazines=2;automatic.definition.rpm=600;automatic.definition.reloadSeconds=.1f;automatic.reset();automatic.ammo=0;
 require(!automatic.advance(.01f,false,false).reloadStarted,"Auto reload ran while disabled");
 automatic.autoReloadEnabled=true;require(automatic.advance(.01f,false,false).reloadStarted,"Auto reload preference did not start a reload");
 for(int i=0;i<15;i++)automatic.advance(.01f,false,false);
 require(automatic.ammo==2&&automatic.spareMagazines==0,"Auto reload did not consume a reserve magazine");
 automatic.reset();automatic.autoReloadEnabled=false;automatic.ammo=0;automatic.definition.autoReload=true;
 require(automatic.advance(.01f,false,false).reloadStarted,"Player preference disabled a native mandatory gadget reload");
 obf2::hud::Animator animator;obf2::hud::Node activeLabel,hiddenLabel;activeLabel.name=hiddenLabel.name="SameLabel";activeLabel.group="VisibleParent";hiddenLabel.group="HiddenParent";
 animator.setVisible(activeLabel,true);animator.setVisible(hiddenLabel,false);animator.advance(.1f);
 require(animator.ownState(activeLabel).alpha==1&&animator.ownState(hiddenLabel).alpha==0,"Two original HUD rows share visibility by label name");
 auto flat=[](Vec3f p,Vec3f& result){p.y=0;result=p;return true;};
 auto gap=[](Vec3f a,Vec3f b){int steps=std::max(1,int(std::ceil(length(b-a)/.1f)));for(int i=0;i<=steps;i++){auto p=a+(b-a)*(float(i)/steps);if(std::abs(p.x)<.35f&&std::abs(p.z)<8)return false;}return true;};
 Navigation nav;nav.build({0,0,0},12,1,flat,gap);auto path=nav.route({-8,0,0},{8,0,0});
 require(!path.empty(),"A* did not route around wall");Vec3f prev{-8,0,0};float detour=0;
 for(auto p:path){require(gap(prev,p),"Navigation shortcut crosses wall");detour+=length(p-prev);prev=p;}
 require(detour>20,"Navigation did not take a detour");
 Vec3f next;require(!nav.step({-1,0,0},{1,0,0},next),"Runtime sweep crossed wall");
 require(!nav.step({0,0,10},{50,0,10},next),"Runtime step left navigation domain");
 nav.build({0,0,0},10,1,flat,[](Vec3f a,Vec3f b){return a.x*b.x>0;});
 require(nav.route({-5,0,0},{5,0,0}).empty(),"Disconnected region used unsafe fallback");
 level::ControlPoint cp;cp.radius=5;cp.team=1;cp.timeToGetControl=2;cp.timeToLoseControl=1;
 CaptureObjective objective;objective.configure(cp);
 for(int i=0;i<130;i++)objective.advance(.025f,{0,0,0},true,{});
 require(objective.captured(),"Capture did not lower enemy flag then raise friendly");
 Enemy defender;defender.feet={0,0,0};std::vector<Enemy> defenders{defender};float old=objective.progress();
 for(int i=0;i<100;i++)objective.advance(.025f,{0,0,0},true,defenders);
 require(objective.contested()&&objective.progress()==old,"Equal occupants did not contest point");
 for(int i=0;i<130;i++)objective.advance(.025f,{20,0,0},true,defenders);
 require(objective.owner()==1,"Enemy could not recapture point");
 objective.reset();for(int i=0;i<130;i++)objective.advance(.025f,{0,0,0},false,{});
 require(objective.owner()==1,"Dead player captured flag");
 auto clear=[](Vec3f,Vec3f){return true;};auto blocked=[](Vec3f,Vec3f){return false;};
 require(capsuleFraction({0,1,-100},{0,1,100},{0,0,0},.25f,1.7f)<.5f,"fast sweep missed torso");
 require(capsuleFraction({0,3,0},{0,0,0},{0,0,0},.25f,1.7f)<1,"vertical head sweep");
 require(capsuleFraction({2,1,-10},{2,1,10},{0,0,0},.25f,1.7f)>1,"miss counted as hit");
 require(capsuleFraction({0,1,0},{0,1,0},{0,0,0},.25f,1.7f)==0,"inside target");
 {
  // A slow fixture isolates flight time, target selection and world collision.
  Encounter::BotKitWeapons loadouts{};
  auto& primary=loadouts[1][1][0];
  primary.capacity=1;primary.magazines=1;primary.rpm=60;primary.velocity=10;primary.lifetime=2;primary.damage=21;
  primary.aiMinRange=8;primary.aiMaxRange=15;
  auto& sidearm=loadouts[1][1][1];sidearm=primary;sidearm.damage=9;sidearm.aiMinRange=0;sidearm.aiMaxRange=7;
  Encounter combat;Enemy bot;bot.team=1;bot.kit=1;
  const auto noPath=[](Vec3f,int){return std::vector<Vec3f>{};};
  const auto hold=[](const Enemy& e){return std::pair{1,e.feet};};
  auto tick=[&](Vec3f at,bool wall){return combat.advanceConquest(.05f,at,1.7f,true,clear,noPath,0,hold,
     [wall](Vec3f a,Vec3f b){return MaterialContact{wall && a.z<=2 && b.z>=2?(2-a.z)/(b.z-a.z):2.f};});};
  auto trial=[&](float range,int slot,float damage,bool wall){
   combat.startConquest({bot},loadouts);
   auto first=tick({0,0,range},wall);
   require(first.shots.size()==1 && first.shots[0].weaponSlot==slot,"Wrong bot weapon for authored target range");
   require(combat.health()==100,"Bot hit before its projectile arrived");
   for(int i=0;i<40;++i)tick({0,0,range},wall);
   require(combat.health()==100-damage && combat.enemies()[0].shots==1,"Projectile obstruction, damage or magazine exhaustion failed");
  };
  trial(5,1,9,false);trial(10,0,21,false);trial(10,0,0,true);
  combat.startConquest({bot},loadouts);tick({0,0,10},false);
  for(int i=0;i<40;++i)tick({4,0,10},false);
  require(combat.health()==100,"In-flight round followed a moving target");
 }
 Encounter e;e.configure({{0,0,10},{3,0,15},{-3,0,20}});
 require(e.trace({0,1,0},{0,1,30}).index==-1,"practice targets take damage");
 e.start();for(int i=0;i<180;i++)e.advance(1.f/60,{0,0,0},1.7f,clear);
 e.advance(.05f,{0,0,0},1.7f,clear);require(e.phase()==EncounterPhase::Fighting,"countdown never ends");
 require(e.trace({0,1,0},{0,1,30}).index==0,"nearest enemy missing");
 require(e.trace({0,1,0},{0,1,30},.2f).index==-1,"bullet goes through wall");
 require(!e.damage(-1,30)&&!e.damage(0,-10),"invalid damage accepted");
 for(int i=0;i<3;i++){for(int j=0;j<4;j++)require(e.damage(i,30),"damage rejected");require(!e.damage(i,30),"corpse counted twice");}
 require(e.phase()==EncounterPhase::Won&&e.kills()==3,"win condition");
 e.start();for(int i=0;i<10000;i++)e.advance(1.f/72,{0,0,0},1.7f,blocked);
 require(e.health()==100,"AI shoots through cover");
 e.pause();require(e.health()==100,"pause damages player");
 for(int i=0;i<20000&&e.alive();i++)e.advance(1.f/72,{0,0,0},1.7f,clear);
 require(e.phase()==EncounterPhase::Dead&&e.health()==0,"return fire cannot kill");
 require(!e.damage(0,30),"dead player damages enemy");
 auto actorsBefore=e.enemies();auto generationBefore=e.generation();auto killsBefore=e.totalKills();
 require(e.respawn()&&e.health()==100&&e.phase()==EncounterPhase::Countdown,"Respawn did not restore player");
 require(e.generation()==generationBefore&&e.totalKills()==killsBefore,"Respawn restarted the whole encounter");
 for(size_t i=0;i<actorsBefore.size();i++)require(e.enemies()[i].health==actorsBefore[i].health&&length(e.enemies()[i].feet-actorsBefore[i].feet)==0,"Respawn changed an enemy");
 require(!e.respawn(),"Living player can respawn");
 e.reset();require(e.health()==100&&e.kills()==0&&e.phase()==EncounterPhase::Practice,"respawn reset");
 for(float hz:{60.f,72.f,90.f,120.f}){
    e.start();for(int i=0;i<int(hz*150)&&e.alive();i++)e.advance(1/hz,{0,0,0},1.7f,clear);
    require(e.phase()==EncounterPhase::Dead&&e.damageEvents()==7,"Display-rate dependent damage or death");
 }
 WeaponState w;w.definition.capacity=30;w.definition.magazines=5;w.definition.rpm=900;w.definition.reloadSeconds=4.375f;w.reset();
 require(w.ammo==30 && w.spareMagazines==4,"M16 spawn stock includes the loaded magazine");
 require(w.advance(.01f,true,false).shot&&w.ammo==29,"first shot");
 for(int i=0;i<1000;i++)require(!w.advance(.01f,true,false).shot,"held trigger fires semi-auto");
 w.cancelInput();require(!w.advance(.01f,true,false).shot,"resume fired held trigger");
 w.advance(.01f,false,false);require(w.advance(.1f,true,false).shot,"released trigger not rearmed");
 require(w.advance(.01f,false,true).reloadStarted,"manual reload");
 for(int i=0;i<100;i++)w.advance(.05f,false,false);
 require(w.ammo==30&&w.spareMagazines==3,"reload ammunition accounting");
 w.ammo=1;
 require(w.replenishReserves(100) && w.ammo==1 && w.spareMagazines==4,"Full supply replaced a partial magazine or exceeded the carry limit");
 require(!w.replenishReserves(10),"Already full reserve stock accepted supply");
 w.advance(.05f,false,false);
 require(w.advance(.05f,true,false).shot && w.ammo==0,"Failed to empty the current magazine");
 require(w.replenishReserves(10) && w.spareMagazines==4,"Fractional supply granted a whole magazine early");
 require(w.replenishReserves(10) && w.ammo==0 && w.spareMagazines==5,"Empty current magazine incorrectly occupied a reserve slot");
 WeaponState smoke;smoke.definition.capacity=1;smoke.definition.magazines=1;smoke.definition.rpm=60;smoke.reset();
 require(smoke.spareMagazines==0 && smoke.advance(.05f,true,false).shot && smoke.ammo==0,"Original smoke grenade spawn stock");
 require(smoke.replenishReserves(25) && smoke.ammo==0 && smoke.replenishReserves(75) &&
         smoke.ammo==1 && smoke.spareMagazines==0 && !smoke.replenishReserves(100),"Single-magazine equipment must resupply the loaded round");
 smoke.definition.capacity=10;smoke.reset();smoke.ammo=1;
 require(smoke.replenishReserves(50) && smoke.ammo==6 && smoke.spareMagazines==0,"Single magazine supply must scale by magazine size");
 WeaponState launcher;launcher.definition.capacity=1;launcher.definition.magazines=3;launcher.definition.rpm=60;
 launcher.definition.reloadSeconds=1;launcher.definition.autoReload=true;launcher.definition.minimumReloadDelay=1.8f;launcher.reset();
 require(launcher.advance(.05f,true,false).shot,"Launcher failed to fire");
 for(int i=0;i<35;i++)require(!launcher.advance(.05f,false,true).reloadStarted,"Reload started inside launcher minimum delay");
 bool started=launcher.advance(.05f,false,false).reloadStarted;
 require(started || launcher.advance(.05f,false,false).reloadStarted,"Automatic reload failed when minimum delay elapsed");
 Encounter waves;waves.configure({{0,0,20},{8,0,20},{-8,0,20}},100,15,3);waves.start();
 for(int i=0;i<65;i++)waves.advance(.05f,{0,0,0},1.7f,blocked);
 for(unsigned wave=1;wave<=3;wave++){
    for(int i=0;i<3;i++)require(waves.damage(i,100),"Wave target damage");
    require(waves.totalKills()==wave*3,"Total kills reset between waves");
    if(wave<3){require(waves.phase()==EncounterPhase::Intermission,"No intermission");unsigned events=0;
        for(int i=0;i<125;i++)events+=waves.advance(.05f,{0,0,0},1.7f,blocked).waveStarted;
        require(events==1&&waves.wave()==wave+1&&waves.health()==100,"Wave start/resupply emitted incorrectly");
    }else require(waves.phase()==EncounterPhase::Won,"Final wave did not end");
 }
 waves.start();for(int i=0;i<65;i++)waves.advance(.05f,{0,0,0},1.7f,blocked);
 for(int i=0;i<3;i++)waves.damage(i,100);
 for(int i=0;i<200;i++)waves.advance(.05f,{0,0,20},1.7f,blocked);
 require(waves.phase()==EncounterPhase::Intermission&&waves.wave()==1,"Unsafe spawn on player was accepted");
 if(argc>1){
  std::ifstream source(std::string(argv[1])+"/sharqi.bfq",std::ios::binary);WorldPoint origin;source.seekg(24);source.read((char*)&origin,sizeof(origin));require(bool(source),"Sharqi scene origin missing");
  Bf2World second;second.load(argv[1],origin,{},sharqi);second.beginRound();
  for(int team:{1,2})for(int kit=0;kit<7;kit++){
   const auto& death=second.soldierVoice({SoldierVoice::Death,team,kit,{},false});
   const auto& revive=second.soldierVoice({SoldierVoice::Revive,team,kit,{},false});
   const auto& injury=second.soldierVoice({SoldierVoice::Injury,team,kit,{},true});
   require(death.clips.size()==15 && revive.clips.size()==4 && injury.clips.size()==5,"Missing soldier sound variants");
   const auto& d=death.clips.front();const auto& r=revive.clips.front();const auto& i=injury.clips.front();
   require(d.spatial && d.pitch>0 && r.spatial && !i.spatial,"Wrong original playback properties");
   require(d.gainAt(2)==1 && std::abs(d.gainAt(6)-d.volume*.51187199f)<1.e-6f &&
           i.gainAt(200)==1,"Wrong soldier sound distance response");
   require(r.referenceDistance>0 && r.gainAt(r.referenceDistance)==1 &&
           std::abs(r.gainAt(20)-r.referenceDistance/20)<1.e-6f,"Invalid revive distance response");
   const auto& timing=second.soundPropagation();
   require(timing.delayTicks(d,16)==0 && timing.delayTicks(d,17)==1 && timing.delayTicks(d,120)==10 &&
           timing.delayTicks(i,120)==0,"Soldier sound propagation timing differs");
   for(auto* bank:{&death,&revive,&injury})for(const auto& clip:bank->clips)
    require(clip.channels==1 && clip.rate>=22050 && clip.samples.size()>1000,"Missing decoded soldier voice samples");
  }
  std::cout<<"SOLDIER VOICES PASS native database and decoded clips for all 14 kit selections\n";
  require(second.round().flags().size()==4,"Sharqi native SP16 flag count");require(second.round().tickets(1)==220&&second.round().tickets(2)==200,"Sharqi native starting tickets");
  int usBase=0;for(const auto& point:second.round().flags())if(point.owner()==2){usBase=point.definition().id;break;}
  std::string reason;require(usBase>0&&second.deploy({2,5,usBase},reason),"Sharqi US deployment");
  for(int i=0;i<400;i++)second.advanceEncounter(.05f,{0,1.65f,0});
  require(second.encounter().enemies().size()==15,"Sharqi SP infantry roster");
  std::cout<<"SHARQI PASS four native flags, US deployment, 15 bots, 220/200 starting tickets\n";
 }
 if(argc>1){std::ifstream scene(std::string(argv[1])+"/karkand.bfq",std::ios::binary);WorldPoint origin;scene.seekg(24);scene.read((char*)&origin,sizeof(origin));require(bool(scene),"scene origin missing");Bf2World world;world.load(argv[1],origin);world.runOfflineChecks();checkManualAmmo(world.equipment());}
 std::cout<<"PASS "<<checks<<" combat assertions\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<" checks: "<<e.what()<<'\n';return 1;}
