#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// The PC audio provider bakes 64 variations for each sound template. One voice
// selects an entire curve, so it keeps the same pair of endpoints within a loop.
struct PlacedSoundPitch {
    struct Point {
        float x, low, high;
        std::array<float,64> values{};
    };
    std::vector<Point> points;

    static unsigned randomDraw(std::uint32_t& state){
        state=state*214013u+2531011u;
        return (state>>16)&32767u;
    }

    static std::shared_ptr<const PlacedSoundPitch> load(std::string text,std::uint32_t& random){
        std::replace(text.begin(),text.end(),'/',' ');
        std::istringstream stream(text);
        float minX,maxX,minY,maxY;
        unsigned randomized,count;
        if(!(stream>>minX>>maxX>>minY>>maxY>>randomized>>count) ||
           randomized!=1 || count<1 || count>1024 || !(minX<maxX && minY<=maxY))return {};
        auto curve=std::make_shared<PlacedSoundPitch>();
        curve->points.reserve(count);
        for(unsigned i=0;i<count;++i){
            Point p{};
            if(!(stream>>p.x>>p.low>>p.high) || !std::isfinite(p.x) ||
               !std::isfinite(p.low) || !std::isfinite(p.high) ||
               p.x<minX || p.x>maxX || p.low<minY || p.high>maxY || p.low>p.high ||
               (i && curve->points.back().x>=p.x))return {};
            p.values[0]=p.low;
            curve->points.push_back(p);
        }
        for(unsigned variant=1;variant<64;++variant)
            for(auto& p:curve->points)
                p.values[variant]=float(double(p.low)+(double(p.high)-p.low)*(randomDraw(random)*double(1.f/32767.f)));
        return curve;
    }

    float at(float phase,unsigned variant) const{
        variant&=63;
        auto next=std::lower_bound(points.begin(),points.end(),phase,[](const Point& p,float value){return p.x<value;});
        if(next==points.begin())return next->values[variant];
        if(next==points.end())return points.back().values[variant];
        const auto& previous=*(next-1);
        const double fraction=(double(phase)-previous.x)/(double(next->x)-previous.x);
        return float(previous.values[variant]+(double(next->values[variant])-previous.values[variant])*fraction);
    }
};

struct PlacedPitchClock {
    std::uint64_t tick=0;
    unsigned variant=0;
    float previousPhase=0, pitch=1;

    void advance(const PlacedSoundPitch& curve,float basePitch,std::size_t clipFrames){
        // Ordinary looping WAVs without labeled sustain regions span the full
        // clip. The original provider tracks nominal 44.1-kHz time at 30 Hz,
        // independently from the pitched audio playback cursor.
        const float phase=float(double((tick*1470)%clipFrames)/double(clipFrames));
        if(phase<previousPhase)++variant;
        pitch=std::clamp(basePitch*curve.at(phase,variant),.3f,2.f);
        previousPhase=phase;
        ++tick;
    }
};
