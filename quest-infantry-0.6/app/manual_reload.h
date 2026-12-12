#pragma once
#include "pcvr/VrPoseMath.h"
#include <cstdint>
#include <memory>

class WeaponState;

// Frame input and all rendered contacts use the same first-person skeleton.
// A second solve for the other eye or a changed animation cannot repeat a pickup.
class QuestManualReload {
public:
    QuestManualReload();
    ~QuestManualReload();
    QuestManualReload(const QuestManualReload&) = delete;
    QuestManualReload& operator=(const QuestManualReload&) = delete;
    void beginFrame(WeaponState&, std::uint64_t origin, std::int64_t time,
                    bool enabled, bool guide, bool leftPressed, bool eject);
    void cancel();
    bool ownsReload() const;
    bool blocksFire() const;
    bool takeRefill(int& previousAmmo, int& previousReserves);
    enum class Cue { None, Remove, Insert };
    struct Feedback { Cue cue=Cue::None; float strength=0; unsigned milliseconds=0; };
    Feedback takeFeedback();
    void prepareTargets(CleanVR::HandTargets&) const;
    void prepareBasis(const CleanVR::Mat native[70], CleanVR::Mat basis[70]) const;
    void adjustPose(const CleanVR::HandTargets&, const CleanVR::Mat native[70],
                    const CleanVR::Mat basis[70], CleanVR::Mat solved[70], bool supporting,
                    bool itemGripSettled=true);
private:
    struct State;
    std::unique_ptr<State> state;
};
