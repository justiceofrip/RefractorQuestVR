#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

struct WaveRegion {
    std::size_t start, end; // Source frames, end exclusive.
};

// BF2 reads the first cue and either its playlist region or labeled text
// region. Authored offsets are source sample frames, also for stereo files.
inline std::optional<WaveRegion> readWaveRegion(std::span<const std::byte> riff,
                                                std::size_t frameCount) {
    std::uint32_t cueId = 0, start = 0;
    bool hasCue = false;
    struct Extent { std::uint32_t cue; std::uint64_t length; };
    std::optional<Extent> playlist, labeled;
    auto is = [&](std::size_t pos, const char* fourcc) {
        return std::memcmp(riff.data()+pos, fourcc, 4) == 0;
    };
    auto u32 = [&](std::size_t pos) {
        return std::uint32_t(riff[pos]) | (std::uint32_t(riff[pos+1]) << 8) |
               (std::uint32_t(riff[pos+2]) << 16) | (std::uint32_t(riff[pos+3]) << 24);
    };
    if (riff.size() < 12 || !is(0,"RIFF") || !is(8,"WAVE")) return {};
    for (std::size_t pos = 12; riff.size()-pos >= 8;) {
        const std::size_t payload = pos+8;
        const std::size_t span = u32(pos+4);
        if (span > riff.size()-payload) return {};
        if (is(pos,"cue ") && span >= 28 && u32(payload) != 0 && !hasCue) {
            cueId = u32(payload+4);
            start = u32(payload+24);
            hasCue = true;
        } else if (is(pos,"plst") && span >= 16 && u32(payload) != 0) {
            playlist = Extent{u32(payload+4), std::uint64_t(u32(payload+8))+1};
        } else if (is(pos,"LIST") && span >= 24 && is(payload,"adtl") &&
                   is(payload+4,"ltxt") && u32(payload+8) >= 8 && u32(payload+8) <= span-12) {
            labeled = Extent{u32(payload+12), u32(payload+16)};
        }
        pos = payload+span;
        if (span % 2 && pos < riff.size()) ++pos;
    }
    const auto extent = playlist ? playlist : labeled;
    if (!hasCue || !extent || extent->cue != cueId || !extent->length ||
        start > frameCount || extent->length > frameCount-start) return {};
    return WaveRegion{start, start+std::size_t(extent->length)};
}
