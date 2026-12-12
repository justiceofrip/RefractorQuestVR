#pragma once
#include "combat_systems.h"
#include "obf2/core/math.h"
#include "obf2/game/object_template.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace refractor::bf2142 {

enum class Bf2142VehicleRole : unsigned {
    Driver,
    Pilot,
    Aimed,
    PitchAimed, // Nekomata hovertank (as_tank, as_hov_light): hull yaw + head/turret pitch
    Passenger,
};

struct Bf2142VehicleProfileEntry {
    std::string_view name;
    Bf2142VehicleRole role;
};

inline std::optional<Bf2142VehicleRole> findVehicleRole(std::string_view seatTemplate) {
    static constexpr Bf2142VehicleProfileEntry kTable[] = {
#include "bf2142/VehicleProfiles.inl"
    };
    const std::string low = refractor::toLowerAscii(seatTemplate);
    for (const auto& entry : kTable) {
        if (entry.name == low) return entry.role;
    }
    return std::nullopt;
}

inline constexpr std::size_t vehicleProfileCount() {
    constexpr Bf2142VehicleProfileEntry kTable[] = {
#include "bf2142/VehicleProfiles.inl"
    };
    return std::size(kTable);
}

struct Bf2142OpticSpec {
    std::string_view weapon;
    obf2::Vec3f center{};
    float halfWidth = 0.01f;
    float halfHeight = 0.01f;
    bool rectangular = false;
    float nativeFactor = 0.5f;
    float magnification = 1.f;
    bool redDot = false;
    bool opaqueLens = false;
};

inline const Bf2142OpticSpec* findGunOptic(std::string_view weaponTemplate) {
    static constexpr Bf2142OpticSpec kOptics[] = {
#include "bf2142/GunOpticsProfiles.inl"
    };
    const std::string low = refractor::toLowerAscii(weaponTemplate);
    for (const auto& o : kOptics) {
        if (o.weapon == low) return &o;
    }
    return nullptr;
}

inline constexpr std::size_t gunOpticCount() {
    constexpr Bf2142OpticSpec kOptics[] = {
#include "bf2142/GunOpticsProfiles.inl"
    };
    return std::size(kOptics);
}

// Compute physical ADS eye-relief visibility [0..1] for Quest standalone rendering.
inline float opticEyeVisibility(const Bf2142OpticSpec& spec, obf2::Vec3f eyeLocalToGun, obf2::Vec3f eyeForwardLocalToGun) {
    const float relief = spec.center.z - eyeLocalToGun.z;
    if (relief < 0.045f || relief > 0.55f || eyeForwardLocalToGun.z < 0.85f) return 0.f;
    const float x = (eyeLocalToGun.x - spec.center.x) / (0.012f + spec.halfWidth);
    const float y = (eyeLocalToGun.y - spec.center.y) / (0.012f + spec.halfHeight);
    const float radial = std::sqrt(x * x + y * y);
    return std::clamp((1.15f - radial) * 3.f, 0.f, 1.f) *
           std::clamp((relief - 0.045f) / 0.03f, 0.f, 1.f) *
           std::clamp((0.55f - relief) / 0.10f, 0.f, 1.f);
}

// --- MechLegs Bipedal Walker Controller (L-5 Riesig & T-39 Bogatyr) ---

struct MechLegsSpec {
    std::string templateName;
    float legLength = 3.2f;
    float legSpacing = 1.9f;
    float stepHeight = 0.85f;
    float footLength = 1.4f;
    float maxWalkSpeed = 7.2f;
    float maxSprintSpeed = 10.5f;
    float legTurnRateRad = 0.95f;
    float torsoYawLimitRad = 1.57f;  // +/- 90 deg relative to legs
    float torsoPitchMinRad = -0.35f; // -20 deg
    float torsoPitchMaxRad = 0.60f;  // +34 deg

    static MechLegsSpec fromRegistry(const obf2::game::Registry& registry, std::string_view mechName) {
        MechLegsSpec spec;
        spec.templateName = std::string(mechName);
        const auto* root = registry.find(spec.templateName);
        if (!root) return spec;

        // Walk child hierarchy looking for ObjectTemplate.create MechLegs.
        std::function<void(const obf2::game::ObjectTemplate&, int)> scan =
            [&](const obf2::game::ObjectTemplate& node, int depth) {
                if (depth > 8) return;
                if (refractor::toLowerAscii(node.className) == "mechlegs") {
                    spec.legLength = node.number("length").value_or(spec.legLength);
                    spec.legSpacing = node.number("spacing").value_or(spec.legSpacing);
                    spec.stepHeight = node.number("stepHeight").value_or(spec.stepHeight);
                    spec.footLength = node.number("footLength").value_or(spec.footLength);
                }
                for (const auto& ch : node.children) {
                    if (const auto* sub = registry.find(ch.name)) scan(*sub, depth + 1);
                }
            };
        scan(*root, 0);
        return spec;
    }
};

struct MechWalkerState {
    obf2::Vec3f position{};
    obf2::Vec3f velocity{};
    float legYaw = 0.f;
    float torsoRelativeYaw = 0.f;
    float torsoPitch = 0.f;
    float stridePhase = 0.f; // 0..2*pi bipedal cycle
    float bobOffset = 0.f;
    bool leftFootPlanted = true;

    struct StepOutput {
        bool stompTriggered = false;
        bool leftFootStomp = false;
        obf2::Vec3f stompPoint{};
    };

    StepOutput step(const MechLegsSpec& spec, float dt, float throttle, float turnInput,
                    bool sprint, float desiredTorsoYawDelta, float desiredTorsoPitchDelta,
                    const std::function<float(float, float)>& terrainHeight) {
        StepOutput out;
        if (!std::isfinite(dt) || dt <= 0.f) return out;
        dt = std::min(dt, 0.05f);

        legYaw += std::clamp(turnInput, -1.f, 1.f) * spec.legTurnRateRad * dt;
        torsoRelativeYaw = std::clamp(torsoRelativeYaw + desiredTorsoYawDelta, -spec.torsoYawLimitRad, spec.torsoYawLimitRad);
        torsoPitch = std::clamp(torsoPitch + desiredTorsoPitchDelta, spec.torsoPitchMinRad, spec.torsoPitchMaxRad);

        const float maxSpeed = (sprint && throttle > 0.2f) ? spec.maxSprintSpeed : spec.maxWalkSpeed;
        const float targetSpeed = std::clamp(throttle, -0.6f, 1.f) * maxSpeed;
        const obf2::Vec3f forward{std::sin(legYaw), 0.f, std::cos(legYaw)};
        const obf2::Vec3f targetVel = forward * targetSpeed;
        const float accelBlend = 1.f - std::exp(-dt * 4.5f);
        velocity.x += (targetVel.x - velocity.x) * accelBlend;
        velocity.z += (targetVel.z - velocity.z) * accelBlend;

        position.x += velocity.x * dt;
        position.z += velocity.z * dt;
        const float groundY = terrainHeight ? terrainHeight(position.x, position.z) : 0.f;

        const float speed = std::hypot(velocity.x, velocity.z);
        const float prevPhase = stridePhase;
        if (speed > 0.25f) {
            // Two footsteps per stride cycle (~3.4 m stride length).
            const float strideMeters = std::max(1.8f, spec.legLength * 1.15f);
            stridePhase = std::fmod(stridePhase + (speed / strideMeters) * 6.2831853f * dt, 6.2831853f);
            bobOffset = std::abs(std::sin(stridePhase)) * (spec.stepHeight * 0.22f);
            // Detect foot-plant crossings at pi and 2*pi.
            const bool crossedPi = (prevPhase < 3.14159265f && stridePhase >= 3.14159265f);
            const bool crossedTwoPi = (stridePhase < prevPhase);
            if (crossedPi || crossedTwoPi) {
                out.stompTriggered = true;
                out.leftFootStomp = crossedPi;
                const obf2::Vec3f right{std::cos(legYaw), 0.f, -std::sin(legYaw)};
                const float side = out.leftFootStomp ? -0.5f : 0.5f;
                out.stompPoint = obf2::Vec3f{position.x, groundY, position.z} + right * (spec.legSpacing * side);
            }
        } else {
            bobOffset *= std::exp(-dt * 8.f);
        }
        position.y = groundY + bobOffset;
        return out;
    }
};

// --- Hovertank Controller (Type 32 Nekomata / Light Hovertank) ---

struct HovertankState {
    obf2::Vec3f position{};
    obf2::Vec3f velocity{};
    float hullYaw = 0.f;
    float turretPitch = 0.f;
    float hoverClearance = 1.15f;

    void step(float dt, float forwardInput, float strafeInput, float yawInput, float pitchDelta,
              const std::function<float(float, float)>& terrainHeight) {
        if (!std::isfinite(dt) || dt <= 0.f) return;
        dt = std::min(dt, 0.05f);

        hullYaw += std::clamp(yawInput, -1.f, 1.f) * 1.45f * dt;
        turretPitch = std::clamp(turretPitch + pitchDelta, -0.22f, 0.45f);

        const obf2::Vec3f fwd{std::sin(hullYaw), 0.f, std::cos(hullYaw)};
        const obf2::Vec3f right{std::cos(hullYaw), 0.f, -std::sin(hullYaw)};
        const obf2::Vec3f wishVel = fwd * (std::clamp(forwardInput, -0.7f, 1.f) * 16.5f) +
                                    right * (std::clamp(strafeInput, -1.f, 1.f) * 9.5f);
        const float damping = 1.f - std::exp(-dt * 2.8f);
        velocity.x += (wishVel.x - velocity.x) * damping;
        velocity.z += (wishVel.z - velocity.z) * damping;
        position.x += velocity.x * dt;
        position.z += velocity.z * dt;

        // 8-point antigrav spring approximation toward target hover clearance above terrain.
        const float targetY = (terrainHeight ? terrainHeight(position.x, position.z) : 0.f) + hoverClearance;
        const float springAccel = (targetY - position.y) * 28.f - velocity.y * 7.5f;
        velocity.y += springAccel * dt;
        position.y = std::max(targetY - 0.55f, position.y + velocity.y * dt);
    }
};

// --- Drop Pod Launcher (APC Pods & Titan Bays: exitThroughPodLauncher) ---

struct DropPodState {
    bool active = false;
    obf2::Vec3f position{};
    obf2::Vec3f velocity{};
    float flightTime = 0.f;

    void launch(obf2::Vec3f launchOrigin, obf2::Vec3f launchDir, float launchSpeed = 52.f) {
        active = true;
        position = launchOrigin;
        const obf2::Vec3f dir = obf2::length(launchDir) > 1e-4f ? obf2::normalize(launchDir) : obf2::Vec3f{0, 1, 0};
        velocity = dir * launchSpeed;
        flightTime = 0.f;
    }

    // Returns true on touchdown (player exits pod safely with zero fall damage).
    bool step(float dt, float steerForward, float steerStrafe, float headingRad,
              const std::function<float(float, float)>& terrainHeight) {
        if (!active || !std::isfinite(dt) || dt <= 0.f) return false;
        dt = std::min(dt, 0.05f);
        flightTime += dt;

        // Gravity + braking thrusters during descent.
        velocity.y -= 18.f * dt;
        if (velocity.y < -26.f) velocity.y = -26.f;

        if (velocity.y < 0.f) {
            const obf2::Vec3f fwd{std::sin(headingRad), 0.f, std::cos(headingRad)};
            const obf2::Vec3f right{std::cos(headingRad), 0.f, -std::sin(headingRad)};
            const obf2::Vec3f steer = fwd * std::clamp(steerForward, -1.f, 1.f) +
                                      right * std::clamp(steerStrafe, -1.f, 1.f);
            velocity.x += steer.x * 16.f * dt;
            velocity.z += steer.z * 16.f * dt;
        }
        position = position + velocity * dt;
        const float groundY = terrainHeight ? terrainHeight(position.x, position.z) : 0.f;
        if (flightTime > 0.35f && position.y <= groundY + 0.5f) {
            position.y = groundY;
            velocity = {};
            active = false;
            return true;
        }
        return false;
    }
};

// --- Titan Mode Round Controller (gpm_ti) ---

struct TitanShipState {
    int team = 1; // 1=PAC, 2=EU
    obf2::Vec3f position{};
    float yaw = 0.f;
    float shield = 1000.f;
    float maxShield = 1000.f;
    float hull = 1000.f;
    float maxHull = 1000.f;
    std::array<float, 4> consoleHealth{250.f, 250.f, 250.f, 250.f};
    float coreHealth = 500.f;
    bool shieldsDown() const { return shield <= 0.f; }
    int consolesRemaining() const {
        int n = 0;
        for (float c : consoleHealth) if (c > 0.f) ++n;
        return n;
    }
    bool coreVulnerable() const { return shieldsDown() && consolesRemaining() == 0; }
    bool coreDestroyed() const { return coreHealth <= 0.f || hull <= 0.f; }
};

struct TitanModeRound {
    std::array<TitanShipState, 3> titans; // indexed by team 1, 2
    float siloIntervalSeconds = 120.f;
    float siloTimer = 0.f;
    float escapeCountdown = -1.f;
    int winningTeam = 0;

    void reset(obf2::Vec3f pacPos, obf2::Vec3f euPos) {
        titans[1] = TitanShipState{};
        titans[1].team = 1;
        titans[1].position = pacPos;
        titans[2] = TitanShipState{};
        titans[2].team = 2;
        titans[2].position = euPos;
        siloTimer = 0.f;
        escapeCountdown = -1.f;
        winningTeam = 0;
    }

    // Apply silo missile strike against targetTeam's Titan.
    void applySiloMissile(int targetTeam, float damage = 125.f) {
        if (winningTeam || (targetTeam != 1 && targetTeam != 2)) return;
        auto& ship = titans[targetTeam];
        if (ship.shield > 0.f) {
            ship.shield = std::max(0.f, ship.shield - damage);
        } else {
            ship.hull = std::max(0.f, ship.hull - damage * 0.6f);
            if (ship.hull <= 0.f && escapeCountdown < 0.f) escapeCountdown = 30.f;
        }
    }

    bool damageConsole(int targetTeam, int consoleIndex, float damage) {
        if (winningTeam || (targetTeam != 1 && targetTeam != 2) || consoleIndex < 0 || consoleIndex >= 4) return false;
        auto& ship = titans[targetTeam];
        if (!ship.shieldsDown() || ship.consoleHealth[consoleIndex] <= 0.f) return false;
        ship.consoleHealth[consoleIndex] = std::max(0.f, ship.consoleHealth[consoleIndex] - damage);
        return ship.consoleHealth[consoleIndex] <= 0.f;
    }

    bool damageCore(int targetTeam, float damage) {
        if (winningTeam || (targetTeam != 1 && targetTeam != 2)) return false;
        auto& ship = titans[targetTeam];
        if (!ship.coreVulnerable() || ship.coreHealth <= 0.f) return false;
        ship.coreHealth = std::max(0.f, ship.coreHealth - damage);
        if (ship.coreHealth <= 0.f && escapeCountdown < 0.f) escapeCountdown = 30.f;
        return ship.coreHealth <= 0.f;
    }

    void advance(float dt, int pacSilosOwned, int euSilosOwned) {
        if (winningTeam || !std::isfinite(dt) || dt <= 0.f) return;
        siloTimer += dt;
        if (siloTimer >= siloIntervalSeconds) {
            siloTimer -= siloIntervalSeconds;
            for (int i = 0; i < pacSilosOwned; ++i) applySiloMissile(2);
            for (int i = 0; i < euSilosOwned; ++i) applySiloMissile(1);
        }
        if (escapeCountdown >= 0.f) {
            escapeCountdown -= dt;
            if (escapeCountdown <= 0.f) {
                if (titans[1].coreDestroyed()) winningTeam = 2;
                else if (titans[2].coreDestroyed()) winningTeam = 1;
            }
        }
    }

    // Convert world position to Titan local carrier deck coordinates (and back) for moving Titans.
    static obf2::Vec3f worldToTitanLocal(const TitanShipState& ship, obf2::Vec3f worldPos) {
        const obf2::Vec3f d = worldPos - ship.position;
        const float c = std::cos(-ship.yaw), s = std::sin(-ship.yaw);
        return {c * d.x + s * d.z, d.y, -s * d.x + c * d.z};
    }
    static obf2::Vec3f titanLocalToWorld(const TitanShipState& ship, obf2::Vec3f localPos) {
        const float c = std::cos(ship.yaw), s = std::sin(ship.yaw);
        return ship.position + obf2::Vec3f{c * localPos.x + s * localPos.z, localPos.y, -s * localPos.x + c * localPos.z};
    }
};

// --- BF2142 4-Class Kit, Heavy/Light Armor & Unlock Tree Resolver ---

struct Bf2142UnlockOption {
    std::string containerName;
    std::string itemTemplate;
    int unlockLevel = 0;
    int unlockBranch = 0;
    int targetItemIndex = 0;
};

struct Bf2142ResolvedKit {
    std::string kitName;
    std::string classLabel;
    int team = 2; // 1=PAC, 2=EU
    bool heavyArmor = false;
    std::string soldierTemplate;
    // 7 physical VR holster slots matching BF2142VR BodyInventory:
    // 0: knife(chest), 1: pistol(R hip), 2: primary(back), 3: kit gear(L belt),
    // 4: rear belt, 5: R rear belt, 6: grenades(front belt)
    std::array<std::string, 7> holsterSlots{};
    std::vector<Bf2142UnlockOption> availableUnlocks;
};

inline Bf2142ResolvedKit resolveBf2142Kit(const obf2::game::Registry& registry,
                                          std::string_view kitName, int team,
                                          bool heavyArmor = false,
                                          const std::vector<std::string>& equippedUnlocks = {}) {
    Bf2142ResolvedKit out;
    out.kitName = std::string(kitName);
    out.team = (team == 1) ? 1 : 2;
    out.heavyArmor = heavyArmor;

    const std::string low = refractor::toLowerAscii(kitName);
    if (low.find("recon") != std::string::npos) out.classLabel = "Recon";
    else if (low.find("assault") != std::string::npos) out.classLabel = "Assault";
    else if (low.find("anti") != std::string::npos || low.find("engineer") != std::string::npos) out.classLabel = "Engineer";
    else out.classLabel = "Support";

    const std::string prefix = (out.team == 1) ? "pac_" : "eu_";
    out.soldierTemplate = prefix + (heavyArmor ? "heavy_soldier" : "light_soldier");

    const auto* kit = registry.find(out.kitName);
    if (!kit) return out;

    auto assignSlot = [&](int itemIndex, const std::string& itemName) {
        if (itemIndex >= 1 && itemIndex <= 7) {
            out.holsterSlots[itemIndex - 1] = itemName;
        }
    };

    for (const auto& child : kit->children) {
        const auto* obj = registry.find(child.name);
        if (!obj) continue;
        const std::string cls = refractor::toLowerAscii(obj->className);
        if (cls == "genericfirearm") {
            const int idx = int(obj->number("itemIndex").value_or(0));
            if (idx >= 1 && idx <= 7) assignSlot(idx, obj->name);
        } else if (cls == "itemcontainer") {
            Bf2142UnlockOption opt;
            opt.containerName = obj->name;
            opt.unlockLevel = int(obj->number("unlockLevel").value_or(0));
            opt.unlockBranch = int(obj->number("unlockBranch").value_or(0));
            for (const auto& sub : obj->children) {
                if (const auto* item = registry.find(sub.name)) {
                    opt.itemTemplate = item->name;
                    opt.targetItemIndex = int(item->number("itemIndex").value_or(0));
                    break;
                }
            }
            if (!opt.itemTemplate.empty()) {
                out.availableUnlocks.push_back(opt);
                for (const auto& chosen : equippedUnlocks) {
                    if (refractor::toLowerAscii(chosen) == refractor::toLowerAscii(opt.itemTemplate) ||
                        refractor::toLowerAscii(chosen) == refractor::toLowerAscii(opt.containerName)) {
                        if (opt.targetItemIndex >= 1 && opt.targetItemIndex <= 7) {
                            assignSlot(opt.targetItemIndex, opt.itemTemplate);
                        }
                    }
                }
            }
        }
    }
    return out;
}

} // namespace refractor::bf2142
