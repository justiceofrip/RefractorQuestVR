#pragma once
#include <cstdint>

// Original BF2 generator shared by cosmetic systems; the caller owns its state.
inline float stockRandomUnit(std::uint32_t& state){
 constexpr std::uint64_t modulus=2147483647u;
 state=std::uint32_t((std::uint64_t(state)*24112u%modulus)*26143u%modulus);
 return float(((state>>7)|1u)+1u)/16777216.f;
}
