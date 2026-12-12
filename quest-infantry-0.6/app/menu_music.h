#pragma once
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>

// The render thread selects a BF2 menu or briefing. A worker decodes Vorbis
// into a small stereo buffer, including while the render thread loads a map.
class MenuMusic {
public:
    MenuMusic();
    ~MenuMusic();
    void load(const std::filesystem::path& directory);
    void select(std::string_view screen);
    void setVolume(float value);
    void setFocused(bool focused);
    size_t mix(std::span<float> stereo,int outputRate);
private:
    struct State;
    std::unique_ptr<State> state;
};
