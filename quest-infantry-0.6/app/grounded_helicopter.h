#pragma once
#include "obf2/core/path.h"
#include <string_view>

inline bool groundedHelicopterTemplate(std::string_view name){
    const auto key=obf2::normalizeAssetPath(name);
    return key=="usthe_uh60" || key=="ahe_ah1z" || key=="ahe_havoc" || key=="ahe_z10" || key=="chthe_z8" || key=="xpak2_tiger";
}
