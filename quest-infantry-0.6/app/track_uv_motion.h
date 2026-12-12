#pragma once
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace questmap {
inline bool hasVerifiedTrackUvs(std::string_view model){return model=="rutnk_t90" || model=="ustnk_m1a2";}

struct TrackUvSettings {
    int translationIndex=-1, rotationIndex=-1;
    std::array<float,2> size{}, limit{}, step{}, scale{1,1};
    bool reverseTranslation=false, reverseRotation=false;
    float radius=0;
};

struct TrackUvMatrix {
    // u' = x*xx + y*yx + tx; v' = x*xy + y*yy + ty.
    float xx=1,xy=0,yx=0,yy=1,tx=0,ty=0;
};
using TrackUvPalette=std::array<TrackUvMatrix,8>;

struct TrackUvMotion {
    std::array<float,3> previous{};
    std::array<float,2> offset{};
    float angle=0;
    bool first=true;

    void advance(const TrackUvSettings& s,const std::array<float,3>& position,
                 const std::array<float,3>& forward,TrackUvPalette& palette){
        std::array<float,3> d{};
        for (unsigned i=0;i<3;++i) d[i]=position[i]-previous[i];
        previous=position;
        const double xx=double(d[0])*d[0], yy=double(d[1])*d[1], zz=double(d[2])*d[2];
        const float distanceSquared=float(zz+yy+xx);
        const float lengthSquared=float(xx+yy+zz);
        constexpr float epsilon=std::numeric_limits<float>::epsilon();
        if (lengthSquared<epsilon) d={};
        else if (std::abs(lengthSquared-1.f)>=epsilon){
            const double inverse=1./std::sqrt(double(lengthSquared));
            for (float& component:d) component=float(component*inverse);
        }
        const double along=double(d[2])*forward[2]+double(d[1])*forward[1]+double(d[0])*forward[0];
        const float travel=first?0.f:float(-std::sqrt(double(distanceSquared))*along);
        first=false;
        if (s.translationIndex>=0){
            for (unsigned i=0;i<2;++i){
                if (s.size[i]==0.f) continue;
                const double change=double(travel)/s.size[i];
                float next=float(s.reverseTranslation?offset[i]-change:offset[i]+change);
                next+=s.step[i];
                const float bound=s.limit[i];
                if (bound>0.f){
                    while(next>bound) next-=bound;
                    while(next<0.f) next+=bound;
                }else if (bound<0.f){
                    while(next<bound) next-=bound;
                    while(next>0.f) next+=bound;
                }
                offset[i]=next;
            }
            auto& matrix=palette.at(s.translationIndex);
            matrix.tx=offset[0];
            matrix.ty=offset[1];
        }
        if (s.rotationIndex>=0){
            constexpr float turn=6.283185482025146484375f;
            const double change=double(travel)/(double(s.radius)*turn)*turn;
            angle=float(s.reverseRotation?angle-change:angle+change);
            while(angle>turn) angle-=turn;
            while(angle<0.f) angle+=turn;
            const double c=std::cos(double(angle)),v=std::sin(double(angle));
            palette.at(s.rotationIndex)={float(c*s.scale[0]),float(-v*s.scale[1]),
                float(v*s.scale[0]),float(c*s.scale[1]),0,0};
        }
    }
};
}
