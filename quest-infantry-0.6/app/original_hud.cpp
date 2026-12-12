#include "original_hud.h"
#include "quest_log.h"
#include "obf2/core/path.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
using namespace obf2;
void OriginalHud::load(FileSystem& source,const level::Level& level,const game::Registry& registry){
    files=&source;hud::Manager::Setup setup;setup.screenWidth=1280;setup.screenHeight=720;setup.team=2;setup.kit=1;setup.levelName=level.name;
    for(int team=1;team<=2;team++)for(const auto& name:level.kits[team])nativeKits[team].push_back(name);
    for(size_t i=0;i<nativeKits[2].size();i++)if(obf2::normalizeAssetPath(nativeKits[2][i]).ends_with("_medic"))setup.kit=int(i);
    hud::Manager::Hooks hooks;
    hooks.requestSpawn=[this](int team,int kit,int group){requestedDeployment=Deployment{team,kit,group};return false;};
    hooks.commitSuicide=[this]{
        if(!deploymentVisible || !deploymentHasPlayer)return;
        const auto& screen=hud.spawnScreen();
        const auto& choice=screen.choice();
        requestedSuicide=Deployment{choice.team,choice.kit,screen.chosenPoint()};
    };
    if(!hud.load(source,engine,&level,registry,setup,std::move(hooks)))throw std::runtime_error("Original BF2 HUD/font could not load");
    hud.gameState(0);hud.updateVariables(true,false);
    // Let the original menu animation graph bring the combat corners into view.
    // Building registers each node's show-animation target. Advancing an
    // unbuilt tree only advances an empty animator and leaves the first frame
    // completely hidden. Warm both the graph and node transitions together.
    for(int i=0;i<120;i++){hud.buildIngame();hud.animate(1.f/60,0,{});}
    __android_log_print(ANDROID_LOG_INFO,"BF2Quest","HUD original tree loaded nodes=%zu live=%zu",hud.tree().nodes().size(),hud.dynamicNodes().size());
}
void OriginalHud::update(float dt,Vec3f eye,float yaw,const Encounter& encounter,const WeaponState& weapon,float stamina,const CaptureObjective& objective,float equippedAbilityCharge,const ConquestRound* round,bool playerDeployed,bool itemHeld){
    auto& flags=hud.variables();auto& text=hud.strings();auto& values=hud.values();
    auto setFlag=[&](const std::string& key,bool value){if(flags[key]!=value){flags[key]=value;hud.markDirty();}};
    auto setText=[&](const std::string& key,std::string value){if(text[key]!=value){text[key]=std::move(value);hud.markDirty();hud.markSpawnDirty();}};
    auto setValue=[&](const std::string& key,float value){if(values[key]!=value){values[key]=value;hud.markDirty();if(deploymentVisible)hud.markSpawnDirty();}};
    hud.gameState(deploymentVisible ? 1 : hud.bigMap() ? 2 : 0);
    const bool hasPlayer=deploymentVisible ? deploymentHasPlayer : encounter.alive() && (!round || playerDeployed);
    hud.updateVariables(hasPlayer,deploymentVisible || hud.map().fullSize());
    const auto& layout=weapon.definition.hud;
    const bool info=hasPlayer && itemHeld && layout.showInfo;
    const bool finiteMagazine=weapon.definition.capacity>=0;
    setFlag("PrimaryAmmoShow",info);
    setFlag("PrimaryAmmoBarShow",info && layout.showAmmo);
    setFlag("PrimaryClipsShow",info && layout.showClips);
    setFlag("PrimaryClipStringShow",info && layout.showClips && layout.hasMag && finiteMagazine && weapon.spareMagazines>=0);
    setFlag("PrimarySingleFireShow",info && weapon.definition.capacity==1);
    setFlag("PrimaryReloadTimeShow",info && weapon.reloadRemaining>0);
    setFlag("SecondaryAmmoShow",false);
    setFlag("PrimaryEternalShow",info && !finiteMagazine);
    setFlag("PrimaryEternalMagsShow",info && finiteMagazine && weapon.spareMagazines<0);
    setFlag("FireRateIconShow",info && layout.hasFireRate);
    setText("PrimaryAmmoString",weapon.ammo<0?"":std::to_string(weapon.ammo));setText("PrimaryClipString",weapon.spareMagazines<0?"":std::to_string(weapon.spareMagazines));
    setText("FireRateIconPathString",info && layout.hasFireRate ?
            "Ingame/Weapons/Icons/Hud/firerate_"+std::to_string(weapon.definition.fireModes[weapon.fireMode%weapon.definition.fireModes.size()])+".tga" : "");
    setValue("PrimaryAmmo",finiteMagazine ? std::clamp(float(weapon.ammo)/std::max(1,weapon.definition.capacity),0.f,1.f) : 1.f);
    setValue("PrimaryReloadTime",weapon.reloadRemaining>0?1-weapon.reloadRemaining/weapon.definition.reloadSeconds:0);
    setValue("PlayerHealth",encounter.health()/encounter.maximumHealth());setValue("PlayerStamina",stamina);
    setFlag("AbilityBarShow",equippedAbilityCharge>=0);
    if(equippedAbilityCharge>=0){
        setText("AbilityIconPath",weapon.definition.abilityIcon);
        setValue("AbilityBar",equippedAbilityCharge);
    }
    for(auto stem:{"PrimaryAmmo","PrimaryClip","PlayerHealth","PlayerSprint"}){setValue(std::string(stem)+"ColorRed",1);setValue(std::string(stem)+"ColorGreen",1);setValue(std::string(stem)+"ColorBlue",1);}
    if(round){
        const int seconds=round->spawnSecondsLeft();
        const bool down=!encounter.alive();
        setFlag("KilledState",down);
        setText("DeathMessage",down?(round->playerRecoverable()?"HUD_TEXT_MENU_YOU_ARE_IN_MAN_DOWN":"HUD_TEXT_MENU_YOU_WERE_KILLED"):"");
        std::string respawnText;
        if(down && seconds>0){
            respawnText=engine.lexicon().text("HUD_TEXT_MENU_TIME_TO_RESPAWN");
            if(!respawnText.empty() && respawnText.back()!=' ')respawnText+=' ';
            respawnText+=std::to_string(seconds);
        }
        setText("TimeToSpawnString",std::move(respawnText));
        std::string spawnMessage="HUD_CENTERINFOBOX_selectspawnpoint";
        if(seconds>0){
            spawnMessage=std::string(engine.lexicon().text("HUD_CENTERINFOBOX_timetospawn"));
            auto at=spawnMessage.find("#TIME#");
            if(at!=std::string::npos)spawnMessage.replace(at,6,std::to_string(seconds));
            else spawnMessage="TIME TO SPAWN: "+std::to_string(seconds);
        }else if(hud.spawnScreen().chosenPoint()>0)spawnMessage="HUD_CENTERINFOBOX_presstospawn";
        setText("SpawnInfoString",spawnMessage);
        setText("FriendlyTicketsString",std::to_string(round->tickets(2)));
        setText("EnemyTicketsString",std::to_string(round->tickets(1)));
        setValue("FriendlyCPs",float(round->owned(2))/round->flags().size());
        setValue("EnemyCPs",float(round->owned(1))/round->flags().size());
        const CaptureObjective* nearby=nullptr;
        for(const auto& cp:round->flags()){
            setValue("QuestPointOwner"+std::to_string(cp.definition().id),float(cp.owner()));
            if(!cp.definition().unableToChangeTeam && cp.inside(eye))nearby=&cp;
        }
        setFlag("CPInterfaceEnabled",nearby && encounter.alive() && !deploymentVisible);
        if(nearby){
            setFlag("CloseToAlliedCP",nearby->owner()==2);setFlag("CloseToAxisCP",nearby->owner()==1);
            setValue("TimePreCPIsNeutral",nearby->flagOwner()==1?nearby->progress():0);
            setValue("TimePreCPIsTaken",nearby->flagOwner()==2?nearby->progress():0);
        }
        setFlag("DisconnectMessageActive",false);
    }else{
    setFlag("KilledState",false);
    std::string message;switch(encounter.phase()){
        case EncounterPhase::Practice:message="Menu: choose kit | Both sticks: recenter | B: reload";break;
        case EncounterPhase::Countdown:message="Deploying in "+std::to_string(int(std::ceil(encounter.timer())));break;
        case EncounterPhase::Intermission:message="Next wave in "+std::to_string(int(std::ceil(encounter.timer())))+" - health and ammunition resupply";break;
        case EncounterPhase::Secure:message="Capture the Hotel flag to finish the encounter";break;
        case EncounterPhase::Won:message="Hotel secured - Menu: deployment";break;
        case EncounterPhase::Dead:message="You are down - Menu: deployment";break;
        default:message="Wave "+std::to_string(encounter.wave())+" of "+std::to_string(encounter.waves())+" - capture the Hotel";break;
    }
    setText("DisconnectMessage",message);setFlag("DisconnectMessageActive",true);
    // This encounter has no conquest ticket simulation yet. Do not put made-up
    // ticket totals into an otherwise original HUD.
    setText("FriendlyTicketsString","");setText("EnemyTicketsString","");
    setValue("FriendlyCPs",objective.owner()==2?1.f:0.f);setValue("EnemyCPs",objective.owner()==1?1.f:0.f);
    setValue("QuestPointOwner"+std::to_string(objective.definition().id),float(objective.owner()));
    }
    mapInfantry.clear();
    const auto& standings=encounter.scores().standings();
    if(round && !standings.empty()){
        for(const auto& actor:encounter.enemies()){
            if(actor.health>0 && actor.team==standings.front().team)
                mapInfantry.push_back({actor.feet.x,actor.feet.z,actor.yaw,false});
        }
    }
    if(playerDeployed && encounter.alive())
        mapInfantry.push_back({eye.x,eye.z,yaw*(3.14159265f/180.f),true});
    hud.updateCombatInfantry(mapInfantry);
    hud.animate(std::clamp(dt,0.f,.05f),settings.rotateMinimap()?yaw:0.f,eye);
    if(deploymentVisible)return; // showDeployment owns the current draw list while selecting a spawn.
    bool changed=false;
    if(hud.dirty()||base.empty()){base=hud.buildIngame();hud.clearDirty();changed=true;}
    for(auto& live:hud.dynamicNodes())if(hud.dynamicChanged(live)||!dynamic.contains(live.node)){dynamic[live.node]=hud.buildDynamic(live);changed=true;}
    frame.clear();for(auto& piece:base){if(piece.live){for(auto& part:dynamic[piece.node])frame.push_back(&part);}else frame.push_back(&piece);}
    if(changed)++serial;
}
bool OriginalHud::pressMapKey(std::string_view key){
    if(deploymentVisible || key.empty())return false;
    if(key==hud.controls().key("c_GIMapZoom")){
        hud.zoomKey(true);
        hud.zoomKey(false);
        return true;
    }
    if(key==hud.controls().key("c_GIMapSize")){
        hud.mapKey(true);
        hud.mapKey(false);
        return true;
    }
    return false;
}
void OriginalHud::showDeployment(bool hasPlayer){
    if(hud.bigMap()){hud.mapKey(true);hud.mapKey(false);}
    if(deploymentHasPlayer!=hasPlayer){deploymentHasPlayer=hasPlayer;hud.markSpawnDirty();}
    hud.gameState(1);hud.updateVariables(hasPlayer,true);
    if(hud.variables()["SuicideButtonShow"]!=hasPlayer){
        hud.variables()["SuicideButtonShow"]=hasPlayer;hud.markSpawnDirty();
    }
    if(!deploymentVisible){
        deploymentVisible=true;requestedDeployment.reset();requestedSuicide.reset();hud.spawnScreen().reset();
        // Register original show-animation targets before advancing them.
        hud.buildSpawn();for(int i=0;i<30;i++)hud.animate(1.f/60,0,{});hud.markSpawnDirty();
    }
    if(spawnPieces.empty()||hud.spawnDirty()||hud.spawnScreen().dirty()){
        spawnPieces=hud.buildSpawn();hud.clearSpawnDirty();hud.spawnScreen().clearDirty();
        // The native deployment is authored at 800x600. Present that whole
        // surface with the same ExactFit mapping as BF2's Flash menu and the
        // supplied PCVR references, instead of nesting a 4:3 panel inside it.
        // Combat HUD anchors retain their normal independent placement.
        for(auto& piece:spawnPieces)for(auto& vertex:piece.geometry.vertices)vertex.position.x*=4.f/3.f;
        frame.clear();for(auto& piece:spawnPieces)frame.push_back(&piece);++serial;
    }
}
void OriginalHud::hideDeployment(){if(deploymentVisible){deploymentVisible=false;spawnPieces.clear();frame.clear();hud.gameState(0);hud.markDirty();++serial;}}
void OriginalHud::clickDeployment(float x,float y){if(deploymentVisible&&std::isfinite(x+y)&&x>=0&&x<1280&&y>=0&&y<720){hud.clickSpawn(640+(x-640)*.75f,y,engine.console());hud.markSpawnDirty();}}
std::optional<OriginalHud::Deployment> OriginalHud::takeDeployment(){auto result=requestedDeployment;requestedDeployment.reset();return result;}
std::optional<OriginalHud::Deployment> OriginalHud::takeSuicide(){
    auto result=requestedSuicide;requestedSuicide.reset();return result;
}
std::string OriginalHud::selectedNativeKit()const{
    const auto& choice=const_cast<hud::Manager&>(hud).spawnScreen().choice();
    auto found=nativeKits.find(choice.team);if(found==nativeKits.end()||choice.kit<0||size_t(choice.kit)>=found->second.size())return {};
    return found->second[choice.kit];
}
std::optional<texture::Texture> OriginalHud::texture(const std::string& name){
    if(name=="#combatarea")return hud.combatAreaOverlay();
    if(name.empty()||name=="#ffffff")return texture::solidColor(1,1,1);
    if(name.size()==7&&name[0]=='#'){unsigned n=std::stoul(name.substr(1),nullptr,16);return texture::solidColor(((n>>16)&255)/255.f,((n>>8)&255)/255.f,(n&255)/255.f);}
    // HUD scripts use paths relative to Menu/HUD/Texture; fonts and level
    // minimaps already carry their own mount prefixes.
    std::vector<std::string> candidates;
    for(const auto& prefix:{std::string{},std::string{"Menu/HUD/Texture/"}}){
        candidates.push_back(prefix+name);candidates.push_back(prefix+name+".dds");
        auto dot=name.rfind('.');if(dot!=std::string::npos)candidates.push_back(prefix+name.substr(0,dot)+".dds");
    }
    for(const auto& p:candidates)if(auto bytes=files->read(p)){if(auto result=texture::loadImage(*bytes))return result;}
    return std::nullopt;
}
