#include "combat_systems.h"
#include "objective.h"
#include "general_options.h"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void require(bool cond, const char* msg) {
    if (!cond) throw std::runtime_error(msg);
}
} // namespace

int main() try {
    using namespace refractor;
    int checks = 0;

    // 1. Generic BF2 (US/MEC/PLA/EU) + BF2142 (PAC/EU) item classification.
    require(classifyItemKind("ushgr_m67") == ItemKind::Grenade, "BF2 US grenade"); ++checks;
    require(classifyItemKind("rgo") == ItemKind::Grenade, "BF2 MEC/PLA grenade"); ++checks;
    require(classifyItemKind("as_emp_grenade") == ItemKind::Grenade, "BF2142 EMP grenade"); ++checks;
    require(classifyItemKind("hgr_smoke") == ItemKind::Smoke, "BF2 smoke"); ++checks;
    require(classifyItemKind("usatp_predator") == ItemKind::Rocket, "BF2 US rocket"); ++checks;
    require(classifyItemKind("chat_eryx") == ItemKind::Rocket, "BF2 PLA rocket"); ++checks;
    require(classifyItemKind("eu_av_pilum") == ItemKind::Rocket, "BF2142 Pilum rocket"); ++checks;
    require(classifyItemKind("usrgl_m203") == ItemKind::Launcher, "BF2 M203"); ++checks;
    require(classifyItemKind("rurgl_gp25") == ItemKind::Launcher, "BF2 MEC GP25"); ++checks;
    require(classifyItemKind("usmin_claymore") == ItemKind::Claymore, "BF2 claymore"); ++checks;
    require(classifyItemKind("eu_ap_mine") == ItemKind::Claymore, "BF2142 AP mine"); ++checks;
    require(classifyItemKind("at_mine") == ItemKind::Mine, "BF2 AT mine"); ++checks;
    require(classifyItemKind("as_motion_mine") == ItemKind::Mine, "BF2142 motion mine"); ++checks;
    require(classifyItemKind("c4_explosives") == ItemKind::C4, "BF2 C4"); ++checks;
    require(classifyItemKind("eu_rdx_pak") == ItemKind::C4, "BF2142 RDX"); ++checks;
    require(classifyItemKind("medikit") == ItemKind::Medkit, "BF2 medkit"); ++checks;
    require(classifyItemKind("eu_medhub") == ItemKind::Medkit, "BF2142 medhub"); ++checks;
    require(classifyItemKind("ammokit") == ItemKind::Ammokit, "BF2 ammokit"); ++checks;
    require(classifyItemKind("as_ammohub") == ItemKind::Ammokit, "BF2142 ammohub"); ++checks;
    require(classifyItemKind("defibrillator") == ItemKind::Defibrillator, "BF2 defib"); ++checks;
    require(classifyItemKind("wrench") == ItemKind::Wrench, "BF2 wrench"); ++checks;
    require(classifyItemKind("eu_repairtool") == ItemKind::Wrench, "BF2142 repair tool"); ++checks;
    require(classifyItemKind("kni_knife") == ItemKind::Knife, "BF2 knife"); ++checks;
    require(classifyItemKind("usrif_m16a2") == ItemKind::Gun, "BF2 rifle"); ++checks;
    require(classifyItemKind("eu_ar") == ItemKind::Gun, "BF2142 assault rifle"); ++checks;

    // 2. Ballistic grenade bounce, fuse, and LOS-occluded splash damage.
    auto flatGround = [](obf2::Vec3f a, obf2::Vec3f b) -> ProjectileHit {
        ProjectileHit h;
        if (a.y >= 0.f && b.y < 0.f) {
            const float t = a.y / (a.y - b.y);
            h.hit = true;
            h.fraction = t;
            h.point = a + (b - a) * t;
            h.normal = {0, 1, 0};
            h.terrain = true;
        }
        return h;
    };
    ExplosiveWorld exWorld;
    WeaponDefinition frag;
    frag.name = "ushgr_m67";
    frag.kind = ItemKind::Grenade;
    frag.velocity = 14.f;
    frag.lifetime = 1.5f;
    frag.explosionRadius = 8.f;
    frag.explosionDamage = 120.f;
    exWorld.spawn(frag, 2, 0, {0, 1.5f, 0}, {0, 0.4f, 1});
    std::vector<ExplosionEvent> dets;
    for (int i = 0; i < 40; ++i) {
        auto stepDets = exWorld.step(0.05f, flatGround, {});
        dets.insert(dets.end(), stepDets.begin(), stepDets.end());
    }
    require(dets.size() == 1, "Frag grenade must detonate once on fuse"); ++checks;
    require(dets[0].position.z > 5.f && dets[0].position.y >= 0.f, "Frag grenade travels and stays above ground"); ++checks;
    const float nearSplash = ExplosiveWorld::splashDamageAt(dets[0], dets[0].position + obf2::Vec3f{2.f, 0.5f, 0});
    const float farSplash = ExplosiveWorld::splashDamageAt(dets[0], dets[0].position + obf2::Vec3f{12.f, 0.5f, 0});
    require(nearSplash > 70.f && nearSplash < 120.f && farSplash == 0.f, "Linear splash falloff"); ++checks;
    auto blockedWall = [](obf2::Vec3f a, obf2::Vec3f b) -> ProjectileHit {
        ProjectileHit h; h.hit = true; h.fraction = 0.5f; h.point = (a + b) * 0.5f; h.normal = {0, 0, -1}; return h;
    };
    require(ExplosiveWorld::splashDamageAt(dets[0], dets[0].position + obf2::Vec3f{2.f, 0.5f, 0}, blockedWall) == 0.f, "Wall occludes splash"); ++checks;

    // 3. Smoke grenade creates obscuring smoke cloud.
    WeaponDefinition smoke;
    smoke.name = "hgr_smoke"; smoke.kind = ItemKind::Smoke; smoke.velocity = 10.f; smoke.lifetime = 0.5f; smoke.explosionRadius = 7.f;
    exWorld.spawn(smoke, 2, 0, {0, 1.5f, 0}, {0, 0, 1});
    for (int i = 0; i < 15; ++i) exWorld.step(0.05f, flatGround, {});
    require(exWorld.smokes.size() == 1, "Smoke cloud created"); ++checks;
    require(exWorld.lineObscuredBySmoke({0, 1, 0}, {0, 1, 15}), "Smoke obscures LOS"); ++checks;

    // 4. C4 plant + remote detonate + Claymore directional cone + AT mine vehicle proximity.
    WeaponDefinition c4;
    c4.name = "c4_explosives"; c4.kind = ItemKind::C4; c4.velocity = 4.f; c4.lifetime = 60.f; c4.explosionRadius = 7.f; c4.explosionDamage = 600.f;
    exWorld.spawn(c4, 2, 0, {0, 0.5f, 0}, {0, -1, 0});
    exWorld.step(0.05f, flatGround, {});
    auto c4Dets = exWorld.detonateRemote(0);
    require(c4Dets.size() == 1 && c4Dets[0].damage >= 600.f, "C4 remote detonation"); ++checks;

    WeaponDefinition claymore;
    claymore.name = "usmin_claymore"; claymore.kind = ItemKind::Claymore; claymore.velocity = 4.f; claymore.armingTime = 0.2f; claymore.triggerRadius = 4.f; claymore.triggerAngle = 90.f;
    exWorld.spawn(claymore, 2, 0, {0, 0.2f, 0}, {0, -0.5f, 1});
    for (int i = 0; i < 6; ++i) exWorld.step(0.05f, flatGround, {});
    // Enemy behind claymore shouldn't trigger; enemy in front should trigger.
    auto behind = exWorld.step(0.05f, flatGround, {{{0, 0.5f, -2.f}, 1, false}});
    require(behind.empty(), "Claymore ignores enemy behind cone"); ++checks;
    auto front = exWorld.step(0.05f, flatGround, {{{0, 0.5f, 2.f}, 1, false}});
    require(front.size() == 1, "Claymore detonates on enemy in front cone"); ++checks;

    WeaponDefinition mine;
    mine.name = "at_mine"; mine.kind = ItemKind::Mine; mine.velocity = 4.f; mine.armingTime = 0.1f; mine.triggerRadius = 3.5f;
    exWorld.spawn(mine, 2, 0, {0, 0.2f, 0}, {0, -1, 0});
    for (int i = 0; i < 4; ++i) exWorld.step(0.05f, flatGround, {});
    require(exWorld.step(0.05f, flatGround, {{{0.5f, 0.5f, 0}, 1, false}}).empty(), "AT mine ignores infantry"); ++checks;
    require(exWorld.step(0.05f, flatGround, {{{1.f, 0.5f, 0}, 1, true}}).size() == 1, "AT mine triggers on enemy vehicle"); ++checks;

    // 5. Vehicle combat: fire, cooldown, reload, EMP disable, damage, wrench repair, critical burn, destruction, respawn.
    VehicleCombatState tank;
    VehicleWeaponSpec cannon;
    cannon.templateName = "ustnk_m1a2_barrel"; cannon.seatIndex = 0; cannon.weaponGroup = 1;
    cannon.rpm = 20.f; cannon.damage = 250.f; cannon.explosionRadius = 5.f; cannon.explosionDamage = 150.f; cannon.magSize = 1; cannon.reloadTime = 2.f;
    tank.weapons.push_back(cannon);
    tank.initFromSpec(1000.f, 0.15f, 3.5f, {10, 0, 10}, {});
    tank.wreckRespawnSeconds = 5.f;
    require(tank.tryFire(0, 1) != nullptr, "Tank cannon fires"); ++checks;
    require(tank.tryFire(0, 1) == nullptr, "Tank cannon reloads after mag empty"); ++checks;
    tank.tick(3.1f);
    require(tank.tryFire(0, 1) != nullptr, "Tank cannon ready after reload"); ++checks;
    tank.applyDamage(200.f, true);
    require(tank.empDisabledSeconds > 0.f && tank.tryFire(0, 1) == nullptr, "EMP disables vehicle weapons"); ++checks;
    tank.tick(4.5f);
    require(tank.repair(100.f) && std::abs(tank.health - 900.f) < 1e-3f, "Wrench repairs damaged vehicle"); ++checks;
    require(tank.applyDamage(950.f, false) && tank.destroyed, "Fatal damage destroys vehicle"); ++checks;
    bool respawned = false;
    for (int i = 0; i < 60; ++i) if (tank.tick(0.1f)) respawned = true;
    require(respawned && !tank.destroyed && tank.health == 1000.f, "Vehicle respawns cleanly"); ++checks;

    // 6. Parachute deploy, glide clamping, and unchuted fall damage.
    ParachuteState chute;
    obf2::Vec3f vel{0, -18.f, 0};
    for (int i = 0; i < 10; ++i) chute.advance(0.05f, false, false, false, false, 30.f, vel, 0, 0, 0);
    auto openRes = chute.advance(0.05f, false, false, true, false, 20.f, vel, 1.f, 0.f, 0.f);
    require(openRes.justOpened && chute.open && vel.y >= -5.51f, "Manual parachute opens and caps descent"); ++checks;
    auto softLand = chute.advance(0.05f, true, false, false, false, 0.f, vel, 0, 0, 0);
    require(softLand.justLanded && softLand.fallDamage == 0.f && !chute.open, "Parachute landing takes zero fall damage"); ++checks;
    vel = {0, -18.f, 0};
    for (int i = 0; i < 10; ++i) chute.advance(0.05f, false, false, false, false, 15.f, vel, 0, 0, 0);
    auto hardLand = chute.advance(0.05f, true, false, false, false, 0.f, vel, 0, 0, 0);
    require(hardLand.fallDamage > 50.f, "Unchuted high-speed impact causes fall damage"); ++checks;

    // 7. Team 1 Conquest capture + finalBleed/60 fix verification.
    obf2::level::GameplayObjects gp;
    obf2::level::ControlPoint cp;
    cp.id = 1; cp.nameKey = "cp_test"; cp.team = 2; cp.position = {0, 0, 0}; cp.radius = 10.f;
    cp.timeToGetControl = 10.f; cp.timeToLoseControl = 10.f; cp.areaValueTeam1 = 100; cp.areaValueTeam2 = 100;
    gp.controlPoints.push_back(cp);
    RoundRules rules;
    rules.startingTickets[1] = 200; rules.startingTickets[2] = 200;
    rules.bleedPerMinute[1] = 60.0; rules.bleedPerMinute[2] = 60.0;
    rules.finalBleed = 600.0; // 10 tickets/sec (not 600/sec!)
    rules.spawnSeconds = 5.f; rules.manDownSeconds = 5.f;
    ConquestRound round;
    round.configure(gp, rules);
    round.start();
    // Team 1 player captures CP from Team 2 (10s neutralize + 10s capture = 20s; CaptureObjective clamps dt to 0.05s).
    for (int i = 0; i < 420; ++i) round.advance(0.05f, {0, 0, 0}, true, {}, nullptr, 1);
    require(round.owner(1) == 1, "Team 1 player captures control point"); ++checks;
    // With Team 2 holding 0 flags and 0 living players, finalBleed=600/min = 10/sec -> after 1.0s ~10 tickets lost, NOT instant 0!
    const int beforeBleed = round.tickets(2);
    for (int i = 0; i < 20; ++i) round.advance(0.05f, {0, 0, 0}, true, {}, nullptr, 1);
    const int lost = beforeBleed - round.tickets(2);
    require(lost >= 9 && lost <= 12 && round.tickets(2) > 0, "finalBleed runs at tickets/minute, not tickets/second"); ++checks;

    // 8. GeneralOptions botSkill & maxBots wiring.
    GeneralOptions opts;
    std::istringstream line("0.2 0.2 0 1 1 1 0 1 1 4 0.8 24 1 255 255 0 204");
    require(opts.read(line) && std::abs(opts.botSkill() - 0.8f) < 1e-4f && opts.maxBots() == 24, "GeneralOptions parses BotSkill and MaxBots"); ++checks;

    std::cout << "COMBAT SYSTEMS PASS " << checks << " checks (items, explosives, vehicles, parachute, Team 1, bleed/60)\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
}
