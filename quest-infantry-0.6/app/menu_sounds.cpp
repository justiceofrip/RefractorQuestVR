#include "menu_sounds.h"
#include "game_voices.h"
#include "map_ambience.h"
#include "obf2/conscript/interpreter.h"
#include "obf2/core/path.h"
#include "obf2/vfs/filesystem.h"
#include <cmath>
#include <sstream>
#include <stdexcept>

void MenuSounds::load(const std::filesystem::path& directory) {
    obf2::FileSystem files;
    std::string error;
    if(!files.mountArchive(directory/"Interface.zip","",&error) ||
       !files.mountArchive(directory/"Map_audio.zip","",&error))throw std::runtime_error(error);
    MenuSounds bank;
    std::map<std::string,size_t> tracks;
    obf2::con::Interpreter parser(files,[&](const obf2::con::Command& command) {
        if(command.lowerPath!="sound.addmenusound")return;
        const std::string id=obf2::normalizeAssetPath(command.argStr(0));
        const auto gain=command.argFloat(2);
        if(id.empty() || !gain || !std::isfinite(*gain) || *gain<0 || *gain>1 || command.argInt(3).value_or(0)!=0)
            throw std::runtime_error("Unsupported menu sound definition: "+id);
        Cue cue{*gain,{}};
        std::istringstream filenames{std::string(command.argStr(1))};
        for(std::string filename;std::getline(filenames,filename,',');) {
            const auto path=obf2::normalizeAssetPath(filename);
            const auto [it,added]=tracks.try_emplace(path,bank.recordings.size());
            if(added)bank.recordings.push_back(path.ends_with(".ogg") ? readVorbisClip(files,path) : readPcmWave(files,path));
            cue.recordings.push_back(it->second);
        }
        if(cue.recordings.empty())throw std::runtime_error("No recordings for menu sound: "+id);
        bank.cues.insert_or_assign(id,std::move(cue));
    });
    parser.runFile("Menu/MenuSounds.con");
    if(bank.cues.empty())throw std::runtime_error("No BF2 menu sound definitions found");
    *this=std::move(bank);
}

bool MenuSounds::play(const std::string& id,GameVoices& voices,std::minstd_rand& random) const {
    auto it=cues.find(obf2::normalizeAssetPath(id));
    if(it==cues.end())return false;
    const auto& cue=it->second;
    const auto index=std::uniform_int_distribution<size_t>(0,cue.recordings.size()-1)(random);
    voices.play(recordings[cue.recordings[index]],GameVoices::Group::Menu,cue.gain);
    return true;
}
