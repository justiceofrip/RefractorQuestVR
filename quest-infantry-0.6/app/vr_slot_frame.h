#pragma once
#include "pcvr/VrPoseMath.h"

namespace CleanVR {
struct SlotFrame {
    bool valid=false,focused=false;
    std::uint64_t tick=0,origin=0;
    Mat head{};
    struct Hand {bool gripValid=false;Mat grip{};float squeeze=0;} hands[2];
};
}
