#pragma once
#include "weapon_state.h"
#include "obf2/conscript/interpreter.h"
#include "obf2/core/path.h"
#include "obf2/vfs/filesystem.h"
#include <cmath>
#include <map>
#include <stdexcept>

class VehicleSoundTweaks {
    std::map<std::string,SoundTemplateTweak> values;
public:
    explicit VehicleSoundTweaks(obf2::FileSystem& files) {
        obf2::con::Interpreter script(files,[&](const obf2::con::Command& c) {
            if(c.lowerPath!="sound.tweaktemplate")return;
            if(c.args.size()!=7)throw std::runtime_error("Invalid PC sound adjustment");
            const auto number=[&](std::size_t i){
                auto v=c.argFloat(i);
                if(!v || !std::isfinite(*v))throw std::runtime_error("Invalid adjustment for "+c.args[0]);
                return *v;
            };
            values[obf2::normalizeAssetPath(c.args[0])]={number(1),number(2),number(3),number(4)};
        });
        if(!script.runFile("Common/Sound/AudioTweak.con"))
            throw std::runtime_error("Missing PC sound adjustments");
    }
    SoundTemplateTweak forSound(std::string_view name) const {
        auto it=values.find(obf2::normalizeAssetPath(name));
        return it==values.end()?SoundTemplateTweak{}:it->second;
    }
};
