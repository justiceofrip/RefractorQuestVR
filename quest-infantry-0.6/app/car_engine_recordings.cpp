#include "car_engine_recordings.h"
#include "mono_region_voice.h"
#include "obf2/core/path.h"
#include "obf2/game/object_template.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <cmath>

std::optional<CarEngineRecordings> CarEngineRecordings::load(obf2::FileSystem& files,
        const obf2::game::Registry& registry, const obf2::game::ObjectTemplate& engine,const VehicleSoundTweaks& tweaks,Style requested) {
    if (engine.className != "Engine") return {};
    const auto* config = engine.component("Audio");
    bool newStyle=false;
    if(config){
        const auto found=config->properties.find("newstyleaudio");
        newStyle=found!=config->properties.end() && !found->second.empty() && found->second.back().asFloat()==1.f;
    }
    if(requested==Style::NewCar && (engine.text("setEngineType")!="c_ETNewCar2" || !newStyle))return {};
    if(requested==Style::Helicopter && (engine.text("setEngineType")!="c_ETHelicopter" || newStyle))return {};
    if(requested==Style::FixedWing && (engine.text("setEngineType")!="c_ETPlane" || newStyle))return {};
    CarEngineRecordings bank;
    const std::string prefix = "s_" + obf2::normalizeAssetPath(engine.name) + "_";
    const std::array<std::string_view, Count> roles{"idle", "rpm1", "rpm2", "load"};
    bool hasLayer = false;
    for (const auto& child : engine.children) {
        const auto name = obf2::normalizeAssetPath(child.name);
        if (!name.starts_with(prefix)) continue;
        const auto found = std::find(roles.begin(), roles.end(), std::string_view(name).substr(prefix.size()));
        if (found == roles.end()) continue;
        const auto* sound = registry.find(child.name);
        if (!sound || sound->className != "Sound" || sound->text("soundFilename").empty()) continue;
        const bool shift = found == roles.begin() + Shift;
        if (sound->number("is3dSound") != 1.f ||
            sound->number("loopCount").value_or(1.f) != (shift ? 1.f : 0.f)) return {};
        auto& layer = bank.layers[found-roles.begin()];
        std::istringstream names{std::string(sound->text("soundFilename"))};
        for (std::string path; std::getline(names,path,',');) {
            if (!files.exists(obf2::normalizeAssetPath(path))) return {};
        }
        if(requested!=Style::NewCar){
            if(shift)return {};
            layer.playRelease=sound->number("stopType").value_or(0)==2.f;
        }
        if(requested==Style::FixedWing){
            if(const auto* direction=sound->property("coneDirection"))
                if(const auto v=direction->asVec3())layer.coneDirection={v->x,v->y,v->z};
            layer.coneInner=std::clamp(sound->number("coneInnerAngle").value_or(360.f),0.f,360.f);
            layer.coneOuter=std::clamp(sound->number("coneOuterAngle").value_or(360.f),0.f,360.f);
            layer.coneOuterGain=std::clamp(sound->number("coneOuterVolume").value_or(0.f),0.f,1.f);
        }
        auto source = loadVoiceBank(files, *sound,tweaks.forSound(sound->name));
        layer.position = source.offset;
        layer.takes = std::move(source.clips);
        if (std::any_of(layer.takes.begin(), layer.takes.end(), [](const PcmClip& clip){ return clip.channels != 1; }))
            return {};
        layer.volume = readSoundEnvelope(std::string(sound->text("volumeEnvelope")));
        layer.pitch = readSoundEnvelope(std::string(sound->text("pitchEnvelope")));
        hasLayer = true;
    }
    return hasLayer ? std::optional(std::move(bank)) : std::nullopt;
}

void CarEngineVoiceMix::start(const CarEngineRecordings& bank, bool includeIntro) {
    voices = {};
    for (std::size_t i = 0; i < CarEngineRecordings::Shift; ++i) {
        const auto& layer = bank.layers[i];
        if (layer.takes.empty()) continue;
        auto& voice = voices[i];
        voice.loop = true;
        voice.enabled = true;
        const auto& region = layer.takes[0].sustainRegion;
        if (i == CarEngineRecordings::Idle && !includeIntro && region)
            voice.frame = double(region->start);
    }
}

void CarEngineVoiceMix::playShift(const CarEngineRecordings& bank, std::size_t authoredTake) {
    if (authoredTake >= bank.layers[CarEngineRecordings::Shift].takes.size()) return;
    voices[CarEngineRecordings::Shift] = {0., authoredTake, true, false};
}

void CarEngineVoiceMix::release(const CarEngineRecordings& bank) {
    for (std::size_t i=0; i<voices.size(); ++i) {
        auto& voice = voices[i];
        if (!voice.enabled || !voice.loop) continue;
        voice.loop = false;
        const auto& clip = bank.layers[i].takes[voice.take];
        if (bank.layers[i].playRelease && clip.sustainRegion && clip.sustainRegion->end < clip.samples.size())
            voice.frame = double(clip.sustainRegion->end);
        else voice.enabled = false;
    }
}

void CarEngineVoiceMix::stop() { voices = {}; }

void CarEngineVoiceMix::mix(const CarEngineRecordings& bank, CarEngineSoundLevels levels,
                            std::span<float> stereo, int outputRate) {
    if (outputRate <= 0) return;
    const std::array<float,CarEngineRecordings::Count> crossfade{1.f, levels.unloaded, levels.loaded, 1.f};
    for (std::size_t i=0; i<voices.size(); ++i) {
        auto& voice = voices[i];
        if (!voice.enabled) continue;
        const auto& layer = bank.layers[i];
        const auto& clip = layer.takes[voice.take];
        const float x = voice.loop ? levels.envelope : 0.f;
        const float volume = soundEnvelopeAt(layer.volume,x) * clip.volume * crossfade[i] *
                             clip.gainAt(placement[i].distance)*placement[i].coneGain;
        // The stock Generic Software provider applies motion after the
        // authored pitch and caps the final source frequency (176400 Hz).
        const double frequency = double(clip.rate) * clip.pitch * soundEnvelopeAt(layer.pitch,x) * (clip.spatial ? placement[i].doppler : 1.f);
        const double step = std::min(frequency,176400.) / outputRate;
        mixMonoRegion(clip,voice.frame,voice.enabled,voice.loop,step,volume,placement[i].pan,stereo);
    }
}
