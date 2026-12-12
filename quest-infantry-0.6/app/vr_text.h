#pragma once
#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

// Layout coordinates are deliberately absent from this key. The same text run
// can be drawn wherever a live widget lays it out.
using VrTextKey=std::tuple<std::string,unsigned,unsigned,unsigned,unsigned>;
struct VrTextSpan {unsigned x=0,y=0;std::vector<std::uint32_t> rgba;};
struct VrTextRun {unsigned baseAlpha=0;std::vector<VrTextSpan> spans;};
