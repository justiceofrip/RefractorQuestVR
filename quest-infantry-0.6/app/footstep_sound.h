#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>

// BF2 flips the active foot at the half-cycle boundary, including during a
// slow or silent update. The input phase comes from its current animation.
struct FootstepSoundState {
    bool firstHalf=false;

    int advance(unsigned pose,bool sprint,float speed,float cycle,float position) {
        const bool nextHalf=.5f*cycle>position;
        const bool changed=nextHalf!=firstHalf;
        firstHalf=nextHalf;
        if(!changed)return -1;
        if(pose==3)return speed<.1f ? 8 : (sprint?7:6);
        if(speed<.1f || pose>2)return -1;
        return pose==0 && sprint ? 3 : int(pose);
    }
};

// BF2Audio uses the Windows C runtime's random stream while constructing its
// variations. It selects the low six bits of the voice's variant at playback.
struct FootstepEnvelope {
    std::array<float,64> variants{};
    float sample(unsigned variant)const{return variants[variant&63];}

    static FootstepEnvelope load(std::string text,std::uint32_t& random) {
        FootstepEnvelope out;
        if(text.empty()){out.variants.fill(1.f);return out;}
        std::replace(text.begin(),text.end(),'/',' ');
        std::istringstream words(text);
        float minX,maxX,minY,maxY,x,low,high;
        unsigned randomized,count;
        if(!(words>>minX>>maxX>>minY>>maxY>>randomized>>count>>x>>low>>high) ||
           count!=1 || randomized>1 || maxY<minY)
            throw std::runtime_error("Unsupported original footstep envelope");
        low=std::clamp(low,minY,maxY);
        high=std::clamp(high,minY,maxY);
        out.variants.fill(low);
        if(randomized)for(unsigned i=1;i<out.variants.size();++i){
            random=random*214013u+2531011u;
            const auto draw=(random>>16)&32767u;
            out.variants[i]=float(double(low)+(double(high)-low)*(draw*double(1.f/32767.f)));
        }
        return out;
    }
};
