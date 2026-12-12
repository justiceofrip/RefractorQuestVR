#pragma once
#include "obf2/core/math.h"
#include "obf2/game/object_template.h"
#include "projectile_world.h"
#include "weapon_state.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace refractor {

inline std::string toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(char(std::tolower(c)));
    return out;
}

// Faction-agnostic and game-agnostic (BF2 US/MEC/PLA/EU + BF2142 PAC/EU) item classification.
inline ItemKind classifyItemKind(std::string_view rawName,
                                 const obf2::game::ObjectTemplate* weapon = nullptr,
                                 const obf2::game::ObjectTemplate* projectile = nullptr) {
    const std::string name = toLowerAscii(rawName);
    auto contains = [&](std::string_view needle) { return name.find(needle) != std::string::npos; };

    // Explicit template-driven signals first (works across mods & BF2142 unlocks).
    if (projectile) {
        if (auto* col = projectile->component("CollisionComp")) {
            auto it = col->properties.find("restorehp");
            if (it != col->properties.end() && !it->second.empty() && it->second.back().asFloat().value_or(0.f) > 0.f)
                return ItemKind::Defibrillator;
        }
        if (auto* det = projectile->component("DetonationComp")) {
            auto rep = det->properties.find("replenishingstrength");
            if (rep != det->properties.end() && !rep->second.empty() && rep->second.back().asFloat().value_or(0.f) > 0.f) {
                if (contains("med") || contains("heal")) return ItemKind::Medkit;
                return ItemKind::Ammokit;
            }
        }
    }
    if (weapon) {
        if (weapon->component("AbilityHud") || weapon->component("AbilityComp")) {
            if (contains("wrench") || contains("repair") || contains("hyd")) return ItemKind::Wrench;
        }
    }

    if (contains("defib") || contains("paddles")) return ItemKind::Defibrillator;
    if (contains("medikit") || contains("medkit") || contains("medhub") || contains("medic_bag") || contains("medicbag"))
        return ItemKind::Medkit;
    if (contains("ammokit") || contains("ammohub") || contains("ammo_bag") || contains("ammobag"))
        return ItemKind::Ammokit;
    if (contains("wrench") || contains("repairtool") || contains("repair_tool") || contains("hub_repair"))
        return ItemKind::Wrench;
    if (contains("kni_") || contains("knife") || contains("combatknife")) return ItemKind::Knife;
    if (contains("smoke") || contains("smk_")) return ItemKind::Smoke;
    if (contains("claymore") || contains("ap_mine") || contains("apmine") || contains("apm")) return ItemKind::Claymore;
    if (contains("at_mine") || contains("atmine") || contains("motion_mine") || contains("motionmine") || contains("min_"))
        return ItemKind::Mine;
    if (contains("c4_") || contains("_c4") || name == "c4" || contains("rdx")) return ItemKind::C4;
    if (contains("hgr_") || contains("grenade") || name == "rgo" || contains("emp_gr")) return ItemKind::Grenade;
    if (contains("rgl_") || contains("m203") || contains("gp25") || contains("gp30") || contains("_gl") || contains("ag36"))
        return ItemKind::Launcher;
    if (contains("atp_") || contains("at_rocket") || contains("eryx") || contains("sraw") || contains("rpg") ||
        contains("pilum") || contains("mitchell") || contains("sudnik") || contains("saaw") || contains("aa_") ||
        contains("av_")) {
        if (projectile) {
            if (auto* det = projectile->component("DetonationComp")) {
                auto rad = det->properties.find("explosionradius");
                if (rad != det->properties.end() && !rad->second.empty() && rad->second.back().asFloat().value_or(0.f) > 0.f)
                    return ItemKind::Rocket;
            }
        }
        if (contains("atp_") || contains("eryx") || contains("sraw") || contains("rpg") || contains("pilum") || contains("mitchell"))
            return ItemKind::Rocket;
    }
    return ItemKind::Gun;
}

// --- Ballistic Explosives, Throwables, Plantables, and Smoke Clouds ---

struct ActiveExplosive {
    ItemKind kind = ItemKind::Grenade;
    int ownerTeam = 2;
    int ownerActor = 0; // 0 = player
    obf2::Vec3f position{};
    obf2::Vec3f velocity{};
    obf2::Vec3f forward{0, 0, 1};
    float lifeRemaining = 4.f;
    float armRemaining = 0.f;
    float gravity = 9.81f;
    float explosionRadius = 6.f;
    float explosionDamage = 110.f;
    float triggerRadius = 0.f;
    float triggerAngleDeg = 180.f;
    int material = -1;
    bool planted = false;
    bool contactDetonate = false;
    bool remoteDetonate = false;
    bool emp = false;
};

struct ExplosionEvent {
    obf2::Vec3f position{};
    float radius = 0.f;
    float damage = 0.f;
    int ownerTeam = 2;
    int ownerActor = 0;
    ItemKind kind = ItemKind::Grenade;
    bool emp = false;
};

struct SmokeCloud {
    obf2::Vec3f position{};
    float radius = 7.f;
    float lifeRemaining = 16.f;
};

struct ExplosiveWorld {
    using TraceFn = std::function<ProjectileHit(obf2::Vec3f, obf2::Vec3f)>;
    std::vector<ActiveExplosive> active;
    std::vector<SmokeCloud> smokes;

    void clear() {
        active.clear();
        smokes.clear();
    }

    void spawn(const WeaponDefinition& item, int ownerTeam, int ownerActor,
               obf2::Vec3f origin, obf2::Vec3f direction, float worldGravity = 9.81f) {
        ActiveExplosive ex;
        ex.kind = item.kind;
        ex.ownerTeam = ownerTeam;
        ex.ownerActor = ownerActor;
        ex.position = origin;
        ex.forward = obf2::length(direction) > 1e-4f ? obf2::normalize(direction) : obf2::Vec3f{0, 0, 1};
        const float speed = item.velocity > 0.5f ? item.velocity
            : (item.kind == ItemKind::Grenade || item.kind == ItemKind::Smoke ? 18.f
            : (item.kind == ItemKind::C4 || item.kind == ItemKind::Mine || item.kind == ItemKind::Claymore ? 5.f : 65.f));
        ex.velocity = ex.forward * speed;
        ex.lifeRemaining = item.lifetime > 0.f ? item.lifetime : (item.kind == ItemKind::Grenade || item.kind == ItemKind::Smoke ? 4.f : 120.f);
        ex.armRemaining = std::max(0.f, item.armingTime);
        ex.explosionRadius = item.explosionRadius > 0.f ? item.explosionRadius
            : (item.kind == ItemKind::Smoke ? 7.f : 5.5f);
        ex.explosionDamage = item.explosionDamage > 0.f ? item.explosionDamage
            : (item.kind == ItemKind::Smoke ? 0.f : std::max(item.damage, 100.f));
        ex.triggerRadius = item.triggerRadius > 0.f ? item.triggerRadius
            : (item.kind == ItemKind::Claymore ? 3.5f : item.kind == ItemKind::Mine ? 3.0f : 0.f);
        ex.triggerAngleDeg = item.triggerAngle;
        ex.material = item.projectileMaterial;
        const float gravScale = item.gravityModifier > 0.f ? item.gravityModifier
            : (item.kind == ItemKind::Rocket ? 0.15f : 1.0f);
        ex.gravity = std::abs(worldGravity) * gravScale;
        ex.contactDetonate = (item.kind == ItemKind::Rocket || item.kind == ItemKind::Launcher);
        ex.remoteDetonate = (item.kind == ItemKind::C4);
        ex.emp = toLowerAscii(item.name).find("emp") != std::string::npos;

        // Enforce BF2 maxPlaced limit for mines/C4/claymores.
        if (item.kind == ItemKind::C4 || item.kind == ItemKind::Claymore || item.kind == ItemKind::Mine) {
            int count = 0;
            for (const auto& existing : active) {
                if (existing.kind == item.kind && existing.ownerActor == ownerActor) ++count;
            }
            const int limit = std::max(1, item.maxPlaced);
            while (count >= limit) {
                auto it = std::find_if(active.begin(), active.end(), [&](const auto& e) {
                    return e.kind == item.kind && e.ownerActor == ownerActor;
                });
                if (it == active.end()) break;
                active.erase(it);
                --count;
            }
        }
        active.push_back(ex);
    }

    std::vector<ExplosionEvent> detonateRemote(int ownerActor) {
        std::vector<ExplosionEvent> events;
        for (auto& ex : active) {
            if (ex.remoteDetonate && ex.ownerActor == ownerActor) {
                events.push_back({ex.position, ex.explosionRadius, ex.explosionDamage, ex.ownerTeam, ex.ownerActor, ex.kind, ex.emp});
                ex.lifeRemaining = 0.f;
            }
        }
        std::erase_if(active, [](const ActiveExplosive& e) { return e.lifeRemaining <= 0.f; });
        return events;
    }

    struct ProximityTarget {
        obf2::Vec3f position{};
        int team = 1;
        bool isVehicle = false;
    };

    std::vector<ExplosionEvent> step(float dt, const TraceFn& trace,
                                     const std::vector<ProximityTarget>& targets) {
        std::vector<ExplosionEvent> events;
        if (!std::isfinite(dt) || dt <= 0.f) return events;
        dt = std::min(dt, 0.05f);

        for (auto& cloud : smokes) cloud.lifeRemaining -= dt;
        std::erase_if(smokes, [](const SmokeCloud& s) { return s.lifeRemaining <= 0.f; });

        for (auto& ex : active) {
            if (ex.armRemaining > 0.f) ex.armRemaining = std::max(0.f, ex.armRemaining - dt);
            bool detonateNow = false;

            if (!ex.planted) {
                ex.velocity.y -= ex.gravity * dt;
                const obf2::Vec3f nextPos = ex.position + ex.velocity * dt;
                const auto hit = trace ? trace(ex.position, nextPos) : ProjectileHit{};
                if (hit.hit) {
                    if (ex.contactDetonate) {
                        ex.position = hit.point + hit.normal * 0.05f;
                        detonateNow = true;
                    } else if (ex.kind == ItemKind::C4 || ex.kind == ItemKind::Claymore || ex.kind == ItemKind::Mine) {
                        ex.position = hit.point + hit.normal * 0.04f;
                        ex.velocity = {};
                        ex.planted = true;
                    } else {
                        // Bounce grenade/smoke with energy damping.
                        ex.position = hit.point + hit.normal * 0.04f;
                        const float vn = obf2::dot(ex.velocity, hit.normal);
                        if (vn < 0.f) {
                            ex.velocity = ex.velocity - hit.normal * (1.45f * vn);
                            ex.velocity = ex.velocity * 0.55f;
                        }
                        if (obf2::length(ex.velocity) < 0.6f && hit.normal.y > 0.5f) {
                            ex.velocity = {};
                            ex.planted = true;
                        }
                    }
                } else {
                    ex.position = nextPos;
                }
            }

            // Proximity checks for armed Claymores (enemy infantry in cone) and AT Mines (enemy vehicles).
            if (!detonateNow && ex.planted && ex.armRemaining <= 0.f && ex.triggerRadius > 0.f) {
                const float r2 = ex.triggerRadius * ex.triggerRadius;
                const float halfConeCos = std::cos(std::clamp(ex.triggerAngleDeg, 1.f, 360.f) * 0.5f * 0.0174532925f);
                for (const auto& t : targets) {
                    if (t.team == ex.ownerTeam) continue;
                    if (ex.kind == ItemKind::Mine && !t.isVehicle) continue;
                    if (ex.kind == ItemKind::Claymore && t.isVehicle) continue;
                    const obf2::Vec3f delta = t.position - ex.position;
                    const float d2 = obf2::dot(delta, delta);
                    if (d2 > r2 || d2 < 1e-6f) continue;
                    if (ex.kind == ItemKind::Claymore && ex.triggerAngleDeg < 359.f) {
                        const obf2::Vec3f dir = delta * (1.f / std::sqrt(d2));
                        if (obf2::dot(dir, ex.forward) < halfConeCos) continue;
                    }
                    detonateNow = true;
                    break;
                }
            }

            if (!ex.remoteDetonate && ex.kind != ItemKind::Claymore && ex.kind != ItemKind::Mine) {
                ex.lifeRemaining -= dt;
                if (ex.lifeRemaining <= 0.f) detonateNow = true;
            } else {
                ex.lifeRemaining -= dt;
            }

            if (detonateNow) {
                if (ex.kind == ItemKind::Smoke) {
                    smokes.push_back({ex.position, ex.explosionRadius, 16.f});
                } else {
                    events.push_back({ex.position, ex.explosionRadius, ex.explosionDamage, ex.ownerTeam, ex.ownerActor, ex.kind, ex.emp});
                }
                ex.lifeRemaining = 0.f;
            }
        }
        std::erase_if(active, [](const ActiveExplosive& e) { return e.lifeRemaining <= 0.f; });
        return events;
    }

    // Compute linear splash falloff with line-of-sight check.
    static float splashDamageAt(const ExplosionEvent& ev, obf2::Vec3f targetPoint, const TraceFn& trace = {}) {
        if (ev.radius <= 0.f || ev.damage <= 0.f) return 0.f;
        const float dist = obf2::length(targetPoint - ev.position);
        if (dist >= ev.radius) return 0.f;
        if (trace && dist > 0.35f) {
            const auto hit = trace(ev.position + obf2::Vec3f{0, 0.15f, 0}, targetPoint);
            if (hit.hit && hit.fraction < 0.95f) return 0.f;
        }
        return ev.damage * (1.f - dist / ev.radius);
    }

    bool lineObscuredBySmoke(obf2::Vec3f a, obf2::Vec3f b) const {
        const obf2::Vec3f ab = b - a;
        const float len2 = obf2::dot(ab, ab);
        if (len2 < 1e-6f) return false;
        for (const auto& s : smokes) {
            const float t = std::clamp(obf2::dot(s.position - a, ab) / len2, 0.f, 1.f);
            const obf2::Vec3f closest = a + ab * t;
            const obf2::Vec3f d = closest - s.position;
            if (obf2::dot(d, d) <= s.radius * s.radius) return true;
        }
        return false;
    }
};

// --- Vehicle Combat, Health, Damage, Repair, Respawn, and Collisions ---

struct VehicleWeaponSpec {
    std::string templateName;
    int seatIndex = 0;
    int weaponGroup = 0;
    float rpm = 400.f;
    float velocity = 450.f;
    float damage = 35.f;
    float explosionRadius = 0.f;
    float explosionDamage = 0.f;
    float gravityModifier = 0.f;
    float lifetime = 3.f;
    int magSize = -1; // -1 = unlimited/heat-based
    float reloadTime = 3.f;
    int projectileMaterial = -1;
    obf2::Vec3f muzzleOffset{0, 0.3f, 2.0f};
};

struct VehicleCombatState {
    float maxHealth = 500.f;
    float health = 500.f;
    float criticalThreshold = 0.15f;
    float burnRatePerSec = 15.f;
    float empDisabledSeconds = 0.f;
    float wreckRespawnSeconds = 30.f;
    float respawnTimer = 0.f;
    float boundingRadius = 2.8f;
    bool destroyed = false;
    obf2::Vec3f spawnPosition{};
    obf2::Vec3f spawnRotation{};
    std::vector<VehicleWeaponSpec> weapons;
    std::vector<float> weaponCooldowns;
    std::vector<int> weaponAmmo;
    std::vector<float> weaponReloads;

    void initFromSpec(float hp, float critFraction, float radius, obf2::Vec3f spawnPos, obf2::Vec3f spawnRot) {
        maxHealth = hp > 10.f ? hp : 500.f;
        health = maxHealth;
        criticalThreshold = std::clamp(critFraction, 0.05f, 0.5f);
        boundingRadius = std::clamp(radius, 1.5f, 12.f);
        spawnPosition = spawnPos;
        spawnRotation = spawnRot;
        destroyed = false;
        respawnTimer = 0.f;
        empDisabledSeconds = 0.f;
        weaponCooldowns.assign(weapons.size(), 0.f);
        weaponReloads.assign(weapons.size(), 0.f);
        weaponAmmo.clear();
        for (const auto& w : weapons) weaponAmmo.push_back(w.magSize);
    }

    bool applyDamage(float amount, bool emp = false) {
        if (destroyed || amount <= 0.f) {
            if (emp && !destroyed) empDisabledSeconds = std::max(empDisabledSeconds, 4.f);
            return false;
        }
        if (emp) empDisabledSeconds = std::max(empDisabledSeconds, 4.f);
        health = std::max(0.f, health - amount);
        if (health <= 0.f) {
            destroyed = true;
            respawnTimer = wreckRespawnSeconds;
            return true; // Newly destroyed
        }
        return false;
    }

    bool repair(float amount) {
        if (destroyed || amount <= 0.f || health >= maxHealth) return false;
        health = std::min(maxHealth, health + amount);
        return true;
    }

    // Returns true if vehicle respawned this tick.
    bool tick(float dt) {
        if (!std::isfinite(dt) || dt <= 0.f) return false;
        if (empDisabledSeconds > 0.f) empDisabledSeconds = std::max(0.f, empDisabledSeconds - dt);
        for (size_t i = 0; i < weapons.size(); ++i) {
            if (weaponCooldowns[i] > 0.f) weaponCooldowns[i] = std::max(0.f, weaponCooldowns[i] - dt);
            if (weaponReloads[i] > 0.f) {
                weaponReloads[i] = std::max(0.f, weaponReloads[i] - dt);
                if (weaponReloads[i] == 0.f) weaponAmmo[i] = weapons[i].magSize;
            }
        }
        if (destroyed) {
            respawnTimer -= dt;
            if (respawnTimer <= 0.f) {
                destroyed = false;
                health = maxHealth;
                respawnTimer = 0.f;
                empDisabledSeconds = 0.f;
                for (size_t i = 0; i < weapons.size(); ++i) {
                    weaponAmmo[i] = weapons[i].magSize;
                    weaponCooldowns[i] = 0.f;
                    weaponReloads[i] = 0.f;
                }
                return true;
            }
            return false;
        }
        if (health > 0.f && health < maxHealth * criticalThreshold) {
            applyDamage(burnRatePerSec * dt, false);
        }
        return false;
    }

    // Attempt to fire active seat/group weapon; returns pointer to fired weapon spec or nullptr.
    const VehicleWeaponSpec* tryFire(int seatIndex, int weaponGroup) {
        if (destroyed || empDisabledSeconds > 0.f) return nullptr;
        for (size_t i = 0; i < weapons.size(); ++i) {
            const auto& w = weapons[i];
            if (w.seatIndex != seatIndex) continue;
            if (weaponGroup >= 0 && w.weaponGroup != weaponGroup) continue;
            if (weaponCooldowns[i] > 0.f || weaponReloads[i] > 0.f) return nullptr;
            if (w.magSize > 0) {
                if (weaponAmmo[i] <= 0) {
                    weaponReloads[i] = w.reloadTime;
                    return nullptr;
                }
                --weaponAmmo[i];
                if (weaponAmmo[i] <= 0) weaponReloads[i] = w.reloadTime;
            }
            weaponCooldowns[i] = 60.f / std::max(1.f, w.rpm);
            return &w;
        }
        return nullptr;
    }

    // Inspect a vehicle ObjectTemplate hierarchy in the Refractor registry to extract armor & seat weapons.
    static VehicleCombatState buildFromRegistry(const obf2::game::Registry& registry,
                                                const std::string& templateName,
                                                obf2::Vec3f spawnPos, obf2::Vec3f spawnRot) {
        VehicleCombatState state;
        float hp = 500.f;
        float crit = 0.15f;
        const auto* root = registry.find(templateName);
        if (root) {
            if (auto* armor = root->component("Armor")) {
                auto getF = [&](const char* k, float fb) {
                    auto it = armor->properties.find(k);
                    return (it != armor->properties.end() && !it->second.empty()) ? it->second.back().asFloat().value_or(fb) : fb;
                };
                hp = getF("maxhitpoints", hp);
                const float critHp = getF("criticaldamage", hp * 0.15f);
                if (hp > 0.f) crit = std::clamp(critHp / hp, 0.05f, 0.45f);
            }
            int nextSeat = 0;
            std::function<void(const obf2::game::ObjectTemplate&, int, int)> walk;
            walk = [&](const obf2::game::ObjectTemplate& node, int seat, int depth) {
                if (depth > 10) return;
                for (const auto& child : node.children) {
                    const auto* sub = registry.find(child.name);
                    if (!sub) continue;
                    int childSeat = seat;
                    if (sub->className == "PlayerControlObject") {
                        childSeat = ++nextSeat;
                    } else if (sub->className == "GenericFireArm") {
                        const std::string low = toLowerAscii(sub->name);
                        if (low.find("horn") != std::string::npos || low.find("flare") != std::string::npos ||
                            low.find("smoke") != std::string::npos || low.find("chaff") != std::string::npos) {
                            continue;
                        }
                        VehicleWeaponSpec spec;
                        spec.templateName = sub->name;
                        spec.seatIndex = seat;
                        spec.weaponGroup = int(sub->number("itemIndex").value_or(0));
                        spec.velocity = sub->number("velocity").value_or(450.f);
                        if (auto* fire = sub->component("Fire")) {
                            auto it = fire->properties.find("roundsperminute");
                            if (it != fire->properties.end() && !it->second.empty())
                                spec.rpm = it->second.back().asFloat().value_or(400.f);
                        }
                        if (auto* ammo = sub->component("Ammo")) {
                            auto itM = ammo->properties.find("magsize");
                            if (itM != ammo->properties.end() && !itM->second.empty())
                                spec.magSize = itM->second.back().asInt().value_or(-1);
                            auto itR = ammo->properties.find("reloadtime");
                            if (itR != ammo->properties.end() && !itR->second.empty())
                                spec.reloadTime = itR->second.back().asFloat().value_or(3.f);
                        }
                        if (const auto* proj = registry.find(sub->text("projectileTemplate"))) {
                            spec.damage = proj->number("damage").value_or(35.f);
                            spec.gravityModifier = proj->number("gravityModifier").value_or(0.f);
                            spec.projectileMaterial = int(proj->number("material").value_or(-1));
                            if (auto* det = proj->component("Detonation")) {
                                auto itR = det->properties.find("explosionradius");
                                if (itR != det->properties.end() && !itR->second.empty())
                                    spec.explosionRadius = itR->second.back().asFloat().value_or(0.f);
                                auto itD = det->properties.find("explosiondamage");
                                if (itD != det->properties.end() && !itD->second.empty())
                                    spec.explosionDamage = itD->second.back().asFloat().value_or(0.f);
                            }
                        }
                        if (child.hasPosition) spec.muzzleOffset = {child.position.x, child.position.y, child.position.z};
                        state.weapons.push_back(std::move(spec));
                        continue;
                    }
                    walk(*sub, childSeat, depth + 1);
                }
            };
            walk(*root, 0, 0);
        }
        state.initFromSpec(hp, crit, 2.8f, spawnPos, spawnRot);
        return state;
    }
};

// --- Parachute & Fall Damage ---

struct ParachuteState {
    bool open = false;
    float airborneTime = 0.f;
    float peakFallSpeed = 0.f;

    struct StepResult {
        float fallDamage = 0.f;
        bool justOpened = false;
        bool justLanded = false;
    };

    void reset() {
        open = false;
        airborneTime = 0.f;
        peakFallSpeed = 0.f;
    }

    StepResult advance(float dt, bool grounded, bool swimming, bool jumpPressed,
                       bool autoDeploy, float altitudeAboveGround, obf2::Vec3f& velocity,
                       float forwardInput, float strafeInput, float headingRad) {
        StepResult res;
        if (!std::isfinite(dt) || dt <= 0.f) return res;
        if (grounded || swimming) {
            if (airborneTime > 0.25f) {
                res.justLanded = true;
                if (!open && !swimming && peakFallSpeed > 11.f) {
                    // Authentic BF2-style fall damage ramp above ~11 m/s impact speed.
                    res.fallDamage = std::clamp((peakFallSpeed - 11.f) * 14.f, 5.f, 100.f);
                }
            }
            reset();
            return res;
        }

        airborneTime += dt;
        const float downwardSpeed = std::max(0.f, -velocity.y);
        if (!open) {
            peakFallSpeed = std::max(peakFallSpeed, downwardSpeed);
            const bool manualOpen = jumpPressed && airborneTime > 0.35f && altitudeAboveGround > 2.5f;
            const bool autoOpen = autoDeploy && downwardSpeed > 10.5f && altitudeAboveGround > 4.0f;
            if (manualOpen || autoOpen) {
                open = true;
                peakFallSpeed = 0.f;
                res.justOpened = true;
            }
        }

        if (open) {
            // Smooth canopy drag and steerable horizontal glide.
            velocity.y = std::max(velocity.y, -5.5f);
            const obf2::Vec3f fwd{std::sin(headingRad), 0.f, std::cos(headingRad)};
            const obf2::Vec3f right{std::cos(headingRad), 0.f, -std::sin(headingRad)};
            const obf2::Vec3f desired = fwd * (4.5f + std::clamp(forwardInput, -1.f, 1.f) * 3.0f) +
                                        right * (std::clamp(strafeInput, -1.f, 1.f) * 2.5f);
            const float blend = 1.f - std::exp(-dt * 4.f);
            velocity.x += (desired.x - velocity.x) * blend;
            velocity.z += (desired.z - velocity.z) * blend;
        }
        return res;
    }
};

// --- Bot Difficulty & Roster Scaling ---

struct BotTuning {
    float skill = 0.5f;        // 0.0 (easy) .. 1.0 (veteran)
    int maxBots = 15;          // 0 .. 63
    bool includeHumans = true;

    float deviationMultiplier() const { return 1.6f - 1.1f * std::clamp(skill, 0.f, 1.f); }
    float reactionScale() const { return 1.45f - 0.85f * std::clamp(skill, 0.f, 1.f); }
    int targetBotCount() const {
        const int clamped = std::clamp(maxBots, 0, 63);
        return includeHumans ? std::max(0, clamped - 1) : clamped;
    }
};

} // namespace refractor
