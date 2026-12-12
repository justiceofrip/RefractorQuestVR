#pragma once
#include "pcvr/CombatFeedback.h"
#include <array>

inline std::array<CleanVR::CombatFeedback::Pulse,2> handheldFeedback(
        CleanVR::CombatFeedback::Shots& history,std::uintptr_t item,std::uint64_t now,bool supported,float percent){
    using namespace CleanVR::CombatFeedback;
    const auto right=history.Observe(item,now,false);
    Pulse left{};
    if(supported){left=right;left.strength*=.55f;}
    return {Strength(left,percent),Strength(right,percent)};
}
