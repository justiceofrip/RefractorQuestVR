#pragma once
#include <map>
#include <string_view>
#include "obf2/hud/manager.h"
#include "encounter.h"
#include "weapon_state.h"
#include "objective.h"
#include "general_options.h"

class OriginalHud {
public:
    void load(obf2::FileSystem& files,const obf2::level::Level& level,const obf2::game::Registry& registry);
    void update(float dt,obf2::Vec3f eye,float yaw,const Encounter& encounter,const WeaponState& weapon,float stamina,const CaptureObjective& objective,float equippedAbilityCharge=-1,const ConquestRound* round=nullptr,bool playerDeployed=false,bool itemHeld=true);
    void showDeployment(bool hasPlayer);
    void hideDeployment();
    bool pressMapKey(std::string_view key);
    void clickDeployment(float x,float y);
    struct Deployment {int team=0,kit=0,point=0;};
    std::optional<Deployment> takeDeployment();
    std::optional<Deployment> takeSuicide();
    std::string selectedNativeKit()const;
    const std::vector<const obf2::hud::DrawPiece*>& pieces()const{return frame;}
    std::optional<obf2::texture::Texture> texture(const std::string& name);
    obf2::hud::Manager& manager(){return hud;}
    unsigned revision()const{return serial;}
    void options(const GeneralOptions& value){
        settings=value;
        hud.values()["MenuBackgroundAlpha"]=value.hudOpacity();
        hud.values()["MenuMapAlpha"]=value.minimapOpacity();
        hud.values()["MenuMapIconAlpha"]=value.mapIconOpacity();
        hud.markDirty();
        hud.markSpawnDirty();
        dynamic.clear();
    }
private:
    obf2::FileSystem* files=nullptr;
    obf2::engine::Engine engine;
    obf2::hud::Manager hud;
    std::vector<obf2::hud::MapInfantry> mapInfantry;
    std::vector<obf2::hud::DrawPiece> base;
    std::map<const obf2::hud::Node*,std::vector<obf2::hud::DrawPiece>> dynamic;
    std::vector<const obf2::hud::DrawPiece*> frame;
    unsigned serial=0;
    std::vector<obf2::hud::DrawPiece> spawnPieces;
    std::map<int,std::vector<std::string>> nativeKits;
    bool deploymentVisible=false;
    bool deploymentHasPlayer=false;
    GeneralOptions settings;
    std::optional<Deployment> requestedDeployment,requestedSuicide;
};
