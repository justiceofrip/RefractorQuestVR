#pragma once
#include <array>
#include <cmath>
#include <istream>
#include <string>

// Protocol emitted by the original movie's GeneralSettings.apply bridge.
// Keep unused native fields in the record; accepting them is not a claim that
// the networking, voting or crosshair systems are implemented.
struct GeneralOptions {
    std::array<double,13> values{.2,.2,0,1,1,1,0,1,1,4,0,15,1};
    std::array<int,4> crosshair{255,255,0,204};
    bool read(std::istream& input){
        auto candidate=*this;
        const double minimum[]{0,0,0,0,0,0,0,0,0,4,0,0,0};
        const double maximum[]{1,1,1,1,1,1,1,1,1,5,1,255,1};
        for(unsigned i=0;i<values.size();i++){
            double value;if(!(input>>value)||!std::isfinite(value)||value<minimum[i]||value>maximum[i])return false;
            if(((i>=3&&i<=9)||i>=11)&&std::floor(value)!=value)return false;
            candidate.values[i]=value;
        }
        for(auto& color:candidate.crosshair){double value;if(!(input>>value)||!std::isfinite(value)||value<0||value>255||std::floor(value)!=value)return false;color=int(value);}
        std::string extra;if(input>>extra)return false;
        *this=candidate;return true;
    }
    bool autoReload()const{return values[5]!=0;}
    bool reverseSelection()const{return values[8]!=0;}
    bool rotateMinimap()const{return values[3]!=0;}
    float hudOpacity()const{return float(1-values[0]);}
    float minimapOpacity()const{return float(1-values[1]);}
    float mapIconOpacity()const{return float(1-values[2]);}
    float botSkill()const{return float(std::clamp(values[10],0.,1.));}
    int maxBots()const{return int(std::clamp(values[11],0.,63.));}
    bool maxBotsIncludeHumans()const{return values[12]!=0;}
};
