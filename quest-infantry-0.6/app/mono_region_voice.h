#pragma once
#include "weapon_state.h"
#include "stereo_gains.h"
#include <algorithm>
#include <cmath>
#include <span>

// Render a mono PC recording into an additive stereo bus. The optional
// labeled region wraps at its end while held, preserving fractional phase.
inline void mixMonoRegion(const PcmClip& clip, double& cursor, bool& enabled,
                          bool loop, double step, float volume, float pan,
                          std::span<float> stereo) {
    const auto sustain = clip.sustainRegion.value_or(WaveRegion{0,clip.samples.size()});
    const auto end = loop ? sustain.end : clip.samples.size();
    const auto gain=dryStereoGains(pan,clip.spatial);
    const float left=volume*gain[0],right=volume*gain[1];
    for (std::size_t frame=0; frame<stereo.size()/2; ++frame) {
        if (cursor>=double(end)) {
            if (!loop || sustain.end<=sustain.start) { enabled=false; break; }
            cursor=sustain.start+std::fmod(cursor-end,double(sustain.end-sustain.start));
        }
        const auto a=std::size_t(cursor);
        const auto b=a+1<end ? a+1 : (loop ? sustain.start : a);
        const float sample=std::lerp(clip.samples[a],clip.samples[b],float(cursor-a));
        stereo[frame*2]+=sample*left;
        stereo[frame*2+1]+=sample*right;
        cursor+=step;
    }
}
