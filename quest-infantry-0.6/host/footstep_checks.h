#pragma once
#include "footstep_sound.h"
#include "soldier_hit.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

inline void checkFootstepReference(const char* settings,const char* trace) {
    SoldierDamageMaterials materials;
    materials.load(settings);
    for(const auto& [material,slots]:materials.footstepSounds()){
        std::cout<<"SURFACE "<<material;
        for(const auto& sound:slots)std::cout<<" "<<(sound.empty()?"-":sound);
        std::cout<<"\n";
    }
    std::ifstream in(trace);
    std::string line;
    std::getline(in,line);
    unsigned count=0;
    while(std::getline(in,line)){
        std::replace(line.begin(),line.end(),',',' ');
        int pose,sprint,previous,enabled,material,halfAfter,expected;
        float speed,length,position;
        std::istringstream row(line);
        if(!(row>>pose>>sprint>>speed>>length>>position>>previous>>enabled>>material>>halfAfter>>expected))
            throw std::runtime_error("Invalid PC footstep trace");
        FootstepSoundState state{bool(previous)};
        const int role=state.advance(pose,sprint!=0,speed,length,position);
        if(state.firstHalf!=bool(halfAfter) || (enabled?role:-1)!=expected || (role<0)!=(material<0))
            throw std::runtime_error("Landing foot or stock sound dispatch disagrees with PC");
        ++count;
    }
    if(count!=1200)throw std::runtime_error("Incomplete PC footstep trace");
    std::cout<<count<<" PC gait and contact dispatch cases passed.\n";
}

inline void checkFootstepEnvelopes(const char* templateFile,const char* trace) {
    std::ifstream source(templateFile),original(trace);
    std::map<std::pair<std::string,std::string>,std::string> envelopes;
    std::string line,active;
    while(std::getline(source,line)){
        std::istringstream row(line);
        std::string command,kind,value;
        row>>command;
        if(command=="ObjectTemplate.create"){row>>kind>>active;continue;}
        if(command=="ObjectTemplate.pitchEnvelope" || command=="ObjectTemplate.volumeEnvelope"){
            row>>value;envelopes[{active,command.substr(15)}]=value;
        }
    }
    unsigned count=0;double worst=0.;
    FootstepEnvelope curve;
    std::getline(original,line);
    while(std::getline(original,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream values(line);
        std::string name,property;std::uint32_t seed;unsigned variant;double expected;
        if(!(values>>name>>property>>seed>>variant>>expected))throw std::runtime_error("Invalid PC footstep envelope capture");
        if(!variant)curve=FootstepEnvelope::load(envelopes.at({name,property}),seed);
        worst=std::max(worst,std::abs(double(curve.sample(variant))-expected));
        ++count;
    }
    if(count!=6712 || worst>1.e-7)throw std::runtime_error("Footstep envelopes disagree with the PC provider");
    std::cout<<count<<" stock footstep volume and pitch values. Maximum error "<<worst<<"\n";
}
