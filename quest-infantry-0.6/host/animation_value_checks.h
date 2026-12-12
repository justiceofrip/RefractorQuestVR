#pragma once
#include "obf2/anim/system.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

inline int checkAnimationValueHolders(const std::filesystem::path& mod,const char* trace) {
    obf2::FileSystem files;
    std::string error;
    if(!files.mountArchive(mod/"Objects_client.zip","Objects",&error))throw std::runtime_error(error);
    const auto system=obf2::anim::System::load(files,"Objects/Soldiers/Common/Animations/AnimationSystem3p.inc",&error);
    if(!system)throw std::runtime_error(error);
    std::ifstream input(trace);
    std::string line;
    std::getline(input,line);
    std::set<std::string> seen;
    unsigned count=0;
    while(std::getline(input,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        std::string name;
        float a,b,c,low,high,reference,speed,scale;
        int active;
        if(!(row>>name>>a>>b>>c>>low>>high>>reference>>speed>>active>>scale))
            throw std::runtime_error("Invalid BF2 animation value trace");
        const auto& holder=system->valueHolders().at(name);
        const float playback=holder.extra==0 ? 1.f : speed/holder.extra;
        if(holder.low!=low || holder.high!=high || holder.extra!=reference ||
           holder.contains(speed)!=bool(active) || std::abs(playback-scale)>1.e-6f)
            throw std::runtime_error("Animation value holder differs from PC for "+name);
        seen.insert(name);
        ++count;
    }
    if(seen.size()!=system->valueHolders().size() || seen.size()!=31 || count!=491)
        throw std::runtime_error("Incomplete stock animation value trace");
    std::cout<<count<<" original PC bounds and playback scales matched across "<<seen.size()<<" value holders.\n";
    return 0;
}
