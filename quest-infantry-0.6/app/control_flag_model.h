#pragma once
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

// The four established IDs remain compatible with existing original flag packs.
inline constexpr std::array<std::string_view,6> controlFlagTemplates={
    "flag_mec","flag_neutral","flag_us","flagpole","flag_ch","flag_eu"
};
inline std::optional<unsigned> controlFlagModel(std::string_view name){
    const auto i=std::find(controlFlagTemplates.begin(),controlFlagTemplates.end(),name);
    if(i==controlFlagTemplates.end())return std::nullopt;
    return 10u+unsigned(i-controlFlagTemplates.begin());
}
