#include "bf2142_systems.h"
#include "game_profile.h"
#include "obf2/session/remote_world.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool cond, const std::string& msg) {
    if (!cond) throw std::runtime_error(msg);
}
} // namespace

int main(int argc, char** argv) try {
    using namespace refractor::bf2142;
    int checks = 0;

    // 1. Vehicle seat roles (122 verified seats) & optical sights (33 verified sights).
    require(vehicleProfileCount() == 122, "All 122 BF2142 vehicle seat profiles loaded"); ++checks;
    require(gunOpticCount() == 33, "All 33 BF2142 optical weapon specs loaded"); ++checks;
    require(findVehicleRole("us_heavy_mech") == Bf2142VehicleRole::Aimed, "Riesig walker is Aimed"); ++checks;
    require(findVehicleRole("as_tank") == Bf2142VehicleRole::PitchAimed, "Nekomata hovertank is PitchAimed"); ++checks;
    require(findVehicleRole("us_ag") == Bf2142VehicleRole::Pilot, "UD-6 Talon gunship is Pilot"); ++checks;
    require(findVehicleRole("eu_titan_playtest") == Bf2142VehicleRole::Passenger, "EU Titan is Passenger"); ++checks;

    const auto* euAr = findGunOptic("eu_ar_rifle");
    require(euAr && std::abs(euAr->magnification - 2.f) < 1e-3f, "SCAR-11 / EU AR optic spec"); ++checks;
    const float visAligned = opticEyeVisibility(*euAr, {0.f, 0.095f, -0.20f}, {0, 0, 1});
    const float visOffAxis = opticEyeVisibility(*euAr, {0.10f, 0.095f, -0.20f}, {0, 0, 1});
    require(visAligned > 0.9f && visOffAxis == 0.f, "Physical ADS eye relief visibility cone"); ++checks;

    // 2. MechLegs bipedal walker controller (L-5 Riesig / T-39 Bogatyr).
    MechLegsSpec mechSpec;
    MechWalkerState mech;
    auto gentleHill = [](float x, float z) { return 0.1f * std::sin(x * 0.1f) + 0.05f * z; };
    int stomps = 0;
    for (int i = 0; i < 120; ++i) {
        auto res = mech.step(mechSpec, 1.f / 30.f, 1.f, 0.2f, true, 0.01f, 0.005f, gentleHill);
        if (res.stompTriggered) ++stomps;
    }
    require(stomps >= 6 && mech.position.z > 15.f, "Mech walker strides forward and triggers footsteps"); ++checks;
    require(mech.torsoRelativeYaw <= mechSpec.torsoYawLimitRad && mech.torsoPitch <= mechSpec.torsoPitchMaxRad,
            "Mech torso clamps within native angular limits"); ++checks;

    // 3. Hovertank antigrav & strafe controller (Nekomata).
    HovertankState neko;
    for (int i = 0; i < 90; ++i) {
        neko.step(1.f / 30.f, 1.f, 0.8f, 0.1f, 0.002f, gentleHill);
    }
    const float expectedH = gentleHill(neko.position.x, neko.position.z) + neko.hoverClearance;
    require(neko.position.x > 5.f && neko.position.z > 10.f && std::abs(neko.position.y - expectedH) < 0.35f,
            "Hovertank strafes and holds antigrav clearance"); ++checks;

    // 4. Drop pod launch, terminal steering, and safe landing.
    DropPodState pod;
    pod.launch({0, 80.f, 0}, {0.2f, 0.95f, 0.2f}, 45.f);
    bool landed = false;
    for (int i = 0; i < 400 && !landed; ++i) {
        landed = pod.step(0.05f, 1.f, 0.5f, 0.f, [](float, float) { return 0.f; });
    }
    require(landed && !pod.active && pod.position.y == 0.f && pod.position.z > 20.f,
            "Drop pod arcs, steers during descent, and lands safely"); ++checks;

    // 5. Titan mode full round loop (silos -> shields -> 4 consoles -> core -> escape -> win).
    TitanModeRound titan;
    titan.reset({-300, 120, 0}, {300, 120, 0});
    titan.titans[1].yaw = 0.785398f;
    // Carrier local-frame round trip.
    const obf2::Vec3f deckWorld = {-295.f, 125.f, 12.f};
    const obf2::Vec3f deckLocal = TitanModeRound::worldToTitanLocal(titan.titans[1], deckWorld);
    const obf2::Vec3f deckBack = TitanModeRound::titanLocalToWorld(titan.titans[1], deckLocal);
    require(obf2::length(deckBack - deckWorld) < 1e-3f, "Moving Titan local-frame transform round trip"); ++checks;
    // Consoles protected while shields up.
    require(!titan.damageConsole(1, 0, 500.f), "Titan consoles invulnerable while shields up"); ++checks;
    // EU owns 4 silos -> 2 missile cycles (8 * 125 = 1000) drops PAC shields!
    titan.advance(120.f, 0, 4);
    require(!titan.titans[1].shieldsDown(), "Shields still at 50% after 4 missiles"); ++checks;
    titan.advance(120.f, 0, 4);
    require(titan.titans[1].shieldsDown(), "PAC Titan shields drop after 8 silo missiles"); ++checks;
    require(!titan.damageCore(1, 500.f), "Titan core invulnerable until all 4 consoles destroyed"); ++checks;
    for (int c = 0; c < 4; ++c) require(titan.damageConsole(1, c, 250.f), "Destroy Titan console");
    require(titan.titans[1].coreVulnerable(), "Titan core unlocked after 4 consoles"); ++checks;
    require(titan.damageCore(1, 500.f) && titan.escapeCountdown > 0.f, "Destroying core starts 30s escape timer"); ++checks;
    titan.advance(31.f, 0, 0);
    require(titan.winningTeam == 2, "EU wins Titan round after core destruction + escape"); ++checks;

    // 6. Optional live BF2142 registry checks against real G:\2142 install.
    if (argc >= 3 && std::string_view(argv[1]) == "--live") {
        auto resolved = refractor::resolveModDirectory(argv[2]);
        require(resolved && resolved->first == refractor::RefractorGame::BF2142, "Resolve BF2142 install"); ++checks;
        obf2::FileSystem fs;
        refractor::mountRefractorMod(fs, resolved->second, true, false);
        auto reg = obf2::session::buildRegistry(fs);

        const auto riesig = MechLegsSpec::fromRegistry(reg, "us_heavy_mech");
        const auto bogatyr = MechLegsSpec::fromRegistry(reg, "as_heavy_mech");
        require(riesig.legLength > 0.f && bogatyr.legLength > 0.f, "Extract MechLegs params from real Riesig & Bogatyr"); ++checks;

        for (const auto& [team, kit] : std::vector<std::pair<int, const char*>>{
                 {1, "Pac_Recon"}, {1, "Pac_Assault"}, {1, "Pac_Anti-Vehicle"}, {1, "Pac_Support"},
                 {2, "EU_Recon"}, {2, "EU_Assault"}, {2, "EU_Anti-Vehicle"}, {2, "EU_Support"}}) {
            auto rk = resolveBf2142Kit(reg, kit, team, true);
            require(!rk.holsterSlots[2].empty() && !rk.availableUnlocks.empty(),
                    std::string("Resolve BF2142 kit & unlocks: ") + kit); ++checks;
        }
        std::cout << "BF2142 LIVE SYSTEMS: riesigLeg=" << riesig.legLength
                  << " bogatyrLeg=" << bogatyr.legLength << " all 8 PAC/EU kits+unlocks verified\n";
    }

    std::cout << "BF2142 SYSTEMS PASS " << checks << " checks\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "BF2142 SYSTEMS FAIL: " << e.what() << "\n";
    return 1;
}
