#pragma once
#include "obf2/conscript/interpreter.h"
#include "obf2/core/path.h"
#include "obf2/level/gameplay.h"
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

struct VehiclePadTiming {
    float minimumDelay = 30.f;
    bool delayAtStart = false;
    float initialSeconds() const { return delayAtStart ? minimumDelay : -1.f; }
};

// The original sim tests its countdown before subtracting this tick. The caller
// advances the clock only while the controlling team's template is available.
inline bool advanceVacantVehiclePad(float& remaining,float dt){
    if(remaining<=0.f)return true;
    remaining-=dt;
    return false;
}

inline std::vector<VehiclePadTiming> loadVehiclePadTiming(obf2::FileSystem& files,
        std::string_view level,const obf2::level::GameplayObjects& gameplay){
    std::map<std::string,VehiclePadTiming> definitions;
    VehiclePadTiming* active=nullptr;
    obf2::con::Interpreter reader(files,[&](const obf2::con::Command& cmd){
        if(cmd.lowerPath=="objecttemplate.create" || cmd.lowerPath=="objecttemplate.activesafe"){
            active=obf2::normalizeAssetPath(cmd.argStr(0))=="objectspawner"?
                &definitions[obf2::normalizeAssetPath(cmd.argStr(1))]:nullptr;
        }else if(active){
            if(cmd.lowerPath=="objecttemplate.minspawndelay" || cmd.lowerPath=="objecttemplate.spawndelay")
                active->minimumDelay=cmd.argFloat(0).value_or(active->minimumDelay);
            else if(cmd.lowerPath=="objecttemplate.spawndelayatstart")
                active->delayAtStart=cmd.argBool(0).value_or(active->delayAtStart);
        }
    });
    const std::string path="Levels/"+std::string(level)+"/GameModes/"+gameplay.gameMode+
        "/"+std::to_string(gameplay.size)+"/GamePlayObjects.con";
    if(!reader.runFile(path,{"host"}))throw std::runtime_error("Missing original vehicle pad configuration: "+path);
    std::vector<VehiclePadTiming> result;
    result.reserve(gameplay.spawners.size());
    for(const auto& pad:gameplay.spawners)result.push_back(definitions.at(obf2::normalizeAssetPath(pad.templateName)));
    return result;
}
