#pragma once
#include "weapon_state.h"
#include <filesystem>
class GameVoices;

struct MenuSounds {
    struct Cue { float gain; std::vector<size_t> recordings; };
    std::map<std::string,Cue> cues;
    std::vector<PcmClip> recordings;
    void load(const std::filesystem::path& directory);
    bool play(const std::string& id,GameVoices& voices,std::minstd_rand& random) const;
};
