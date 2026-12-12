#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace groundEngine {
// PC curves store one float per percentage point, then interpolate at the actual input.
template<size_t N>
constexpr float sampleAtPercent(const std::array<int,N>& percent, const std::array<float,N>& values, int at) {
    for(size_t i=1;i<N;++i){
        if(at<=percent[i]){
            const int span=percent[i]-percent[i-1], offset=at-percent[i-1];
            return float(((span-offset)*double(values[i-1])+offset*double(values[i]))/span);
        }
    }
    return values.back();
}

template<typename Sample>
inline double lookup(float input,const Sample& sample) {
    const double offset=double(std::clamp(input,0.f,1.f))*100.0;
    const int index=int(offset);
    const double fraction=offset-index;
    return (1.0-fraction)*sample(index)+fraction*sample(index+1);
}

inline double torqueCurve(float rpm) {
    static constexpr auto table=[] {
        std::array<float,102> samples{};
        constexpr std::array<int,6> percent{0,10,30,60,85,100};
        constexpr std::array<float,6> torque{.7f,.8f,.9f,1.f,.85f,.7f};
        for(size_t i=0;i<samples.size();++i)samples[i]=sampleAtPercent(percent,torque,int(i));
        return samples;
    }();
    return lookup(std::abs(rpm),[](int i){return table[i];});
}
}

struct CarGearboxSpec {
    int forwardGears;
    float upshiftRpm, changeSeconds, idleRpm, maximumRpm;
    std::array<float,5> authoredRatios;

    double gearRatio(int gear) const {
        if(gear==0)return 1.2f*gearRatio(1);
        const std::array<int,6> percent{0,20,40,60,80,100};
        const std::array<float,6> values{1.f,authoredRatios[0],authoredRatios[1],
            authoredRatios[2],authoredRatios[3],authoredRatios[4]};
        return groundEngine::lookup(float(gear)/forwardGears,[&](int at){
            return groundEngine::sampleAtPercent(percent,values,at);
        });
    }
};

struct CarGearbox {
    int gear=1, pending=0;
    float rpm=0, clutch=1;
    bool braking=false;

    // wheelFeedback is the mean driven-wheel angular speed after the native
    // RPM, differential and current gear conversions.
    void advance(const CarGearboxSpec& spec,float throttle,float wheelFeedback,
                 float noseY,float forwardSpeed,float dt,bool powered=true) {
        auto direction=[](float v){return (v>.04f)-(v<-.04f);};
        braking=direction(throttle)+direction(rpm)==0;
        const float demand=throttle*clutch;
        if((demand<rpm && rpm>0) || (demand>rpm && rpm<0)){
            if(braking)rpm*=.9f;
            rpm*=std::abs(throttle)<.05f?.96f:.99f;
        }
        if(std::abs(rpm)<.05f){
            if(gear==1 && throttle<-.5f)pending=-1;
            if(gear==0 && throttle>-.05f)pending=1;
        }
        // The PC stores the blended RPM and the updated clutch after each full expression.
        const double driven=std::max(0.0,(std::abs(double(wheelFeedback))-spec.idleRpm)/(double(spec.maximumRpm)-spec.idleRpm));
        const double speed=std::abs(rpm)*(1.0-clutch)+driven*clutch;
        // The original engine clears RPM before clutch and shift logic when power is off.
        rpm=powered?float(std::clamp(gear==0?-speed:speed,-1.0,double(1.2f))):0.f;
        const double clutchStep=2.0*dt/spec.changeSeconds;
        if(pending || braking)clutch=float(std::max(0.0,clutch-clutchStep));
        else clutch=float(std::min(1.0,clutch+clutchStep));
        if(braking && clutch<.05f && rpm<.1f)gear=1;
        if(pending && clutch<=.05f){gear+=pending;pending=0;}
        if(rpm>spec.upshiftRpm && gear<spec.forwardGears && clutch>.95f){
            if(noseY<.174f || forwardSpeed<=0)pending=1;
        }else if(gear>1 && clutch>.95f && rpm/spec.gearRatio(gear)*spec.gearRatio(gear-1)<.55f){
            pending=-1;
        }
    }
};

