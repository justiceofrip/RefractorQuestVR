#include "game_profile.h"
#include "obf2/level/gameplay.h"
#include "obf2/level/level.h"
#include "obf2/mesh/bf2_mesh.h"
#include "obf2/mesh/collision.h"
#include "obf2/mesh/skeleton.h"
#include "obf2/session/remote_world.h"
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool cond, const std::string& msg) {
    if (!cond) throw std::runtime_error(msg);
}
} // namespace

int main(int argc, char** argv) try {
    using namespace refractor;
    int checks = 0;

    // Offline unit checks for GameProfile.
    const auto bf2 = GameProfile::bf2();
    const auto bf2142 = GameProfile::bf2142();
    require(bf2.kitsPerTeam == 7 && !bf2.splitCategoryArchives && !bf2.hasTitanMode, "BF2 profile defaults"); ++checks;
    require(bf2142.kitsPerTeam == 4 && bf2142.splitCategoryArchives && bf2142.hasTitanMode && bf2142.hasHeavyArmorVariant,
            "BF2142 profile defaults"); ++checks;

    // Optional live verification against real BF2 & BF2142 installations:
    //   refractor_vfs_checks --live "<bf2_root>" "<bf2142_root>"
    if (argc >= 4 && std::string_view(argv[1]) == "--live") {
        // --- Verify BF2 ---
        auto resolvedBf2 = resolveModDirectory(argv[2]);
        require(resolvedBf2 && resolvedBf2->first == RefractorGame::BF2, "Detect BF2 installation"); ++checks;
        auto bf2Maps = discoverInstalledMaps(resolvedBf2->second, RefractorGame::BF2);
        require(!bf2Maps.empty(), "Discover BF2 maps"); ++checks;
        obf2::FileSystem bf2Fs;
        std::vector<std::string> bf2Warn;
        const int bf2Mounts = mountRefractorMod(bf2Fs, resolvedBf2->second, true, true, &bf2Warn);
        require(bf2Mounts >= 4, "Mount BF2 archives dynamically"); ++checks;
        std::cout << "BF2 LIVE: mounted=" << bf2Mounts << " maps=" << bf2Maps.size() << "\n";

        // --- Verify BF2142 ---
        auto resolved2142 = resolveModDirectory(argv[3]);
        require(resolved2142 && resolved2142->first == RefractorGame::BF2142, "Detect BF2142 installation"); ++checks;
        auto maps2142 = discoverInstalledMaps(resolved2142->second, RefractorGame::BF2142);
        require(maps2142.size() >= 10, "Discover BF2142 maps"); ++checks;
        int sp2142 = 0, titan2142 = 0;
        for (const auto& m : maps2142) {
            if (m.supportsSingleplayer) ++sp2142;
            if (m.supportsTitan) ++titan2142;
        }
        require(sp2142 > 0 && titan2142 > 0, "BF2142 maps include SP and Titan modes"); ++checks;

        obf2::FileSystem fs2142;
        std::vector<std::string> warn2142;
        const int mounts2142 = mountRefractorMod(fs2142, resolved2142->second, true, true, &warn2142);
        require(mounts2142 >= 20, "Mount BF2142 split Objects/Sound archives dynamically"); ++checks;

        // Build full BF2142 ObjectTemplate registry directly from mounted split archives!
        auto reg2142 = obf2::session::buildRegistry(fs2142);
        require(reg2142.find("us_heavy_mech") != nullptr, "BF2142 L-5 Riesig walker template parsed"); ++checks;
        require(reg2142.find("as_heavy_mech") != nullptr, "BF2142 T-39 Bogatyr walker template parsed"); ++checks;
        require(reg2142.find("as_tank") != nullptr, "BF2142 Nekomata hovertank template parsed"); ++checks;
        require(reg2142.find("Pac_Recon") != nullptr, "BF2142 Pac_Recon kit parsed"); ++checks;
        require(reg2142.find("EU_Assault") != nullptr, "BF2142 EU_Assault kit parsed"); ++checks;

        // Decode real BF2142 1P skeleton from Soldiers_server.zip (70 bones!).
        auto skeBytes = fs2142.read("objects/soldiers/common/animations/1p_setup.ske");
        require(skeBytes.has_value(), "Read BF2142 1p_setup.ske from Objects/Soldiers_server.zip"); ++checks;
        std::string skeErr;
        auto ske = obf2::mesh::loadSkeleton(*skeBytes, &skeErr);
        require(ske.has_value() && ske->bones.size() == 70, "Parse BF2142 70-bone 1P skeleton: " + skeErr); ++checks;

        // Decode real BF2142 walker BundledMesh + CollisionMesh (BF2142 mounts vehicles directly under objects/vehicles/<name>/)!
        auto mechMeshBytes = fs2142.read("objects/vehicles/us_heavy_mech/meshes/us_heavy_mech.bundledmesh");
        require(mechMeshBytes.has_value(), "Read BF2142 us_heavy_mech.bundledmesh"); ++checks;
        std::string meshErr;
        auto mechMesh = obf2::mesh::load(*mechMeshBytes, obf2::mesh::Kind::Bundled, &meshErr);
        require(mechMesh.has_value() && !mechMesh->geometries.empty(), "Parse BF2142 walker BundledMesh: " + meshErr); ++checks;

        auto mechColBytes = fs2142.read("objects/vehicles/us_heavy_mech/meshes/us_heavy_mech.collisionmesh");
        require(mechColBytes.has_value(), "Read BF2142 us_heavy_mech.collisionmesh"); ++checks;
        auto mechCol = obf2::mesh::loadCollisionMesh(*mechColBytes, &meshErr);
        require(mechCol.has_value() && !mechCol->parts.empty(), "Parse BF2142 walker CollisionMesh: " + meshErr); ++checks;

        // Load a real BF2142 level (Suez_Canal) including 5-arg setKit, terraindata.raw, heightmap, and GamePlayObjects!
        std::string lvlErr;
        require(obf2::level::mountLevel(fs2142, resolved2142->second, "Suez_Canal", &lvlErr),
                "Mount BF2142 Suez_Canal: " + lvlErr); ++checks;
        auto level2142 = obf2::level::loadLevel(fs2142, "Suez_Canal", &lvlErr);
        require(level2142.has_value() && level2142->primary.size > 0 && !level2142->heights.empty(),
                "Load BF2142 Suez_Canal terrain & heightmap: " + lvlErr); ++checks;
        require(!level2142->kits[1][0].empty() && !level2142->kitHeavySoldiers[1][0].empty(),
                "Parse BF2142 5-arg setKit light + heavy soldiers"); ++checks;

        auto gp2142 = obf2::level::loadBestGameplayObjects(fs2142, "Suez_Canal", "gpm_sp", 16, &lvlErr);
        require(gp2142.has_value() && !gp2142->controlPoints.empty() && !gp2142->spawnPoints.empty(),
                "Load BF2142 Suez_Canal GamePlayObjects: " + lvlErr); ++checks;

        auto titanGp = obf2::level::loadGameplayObjects(fs2142, "Suez_Canal", "gpm_ti", 48, &lvlErr);
        require(titanGp.has_value() && !titanGp->controlPoints.empty(),
                "Load BF2142 Suez_Canal Titan gpm_ti/48 GamePlayObjects: " + lvlErr); ++checks;

        std::cout << "BF2142 LIVE: mounted=" << mounts2142
                  << " maps=" << maps2142.size() << " (SP=" << sp2142 << ", Titan=" << titan2142 << ")"
                  << " walkerGeoms=" << mechMesh->geometries.size()
                  << " suezHeightmap=" << level2142->primary.size << "x" << level2142->primary.size
                  << " suezSP_CPs=" << gp2142->controlPoints.size()
                  << " suezTitan_CPs=" << titanGp->controlPoints.size()
                  << " heavySoldier=" << level2142->kitHeavySoldiers[1][0] << "\n";
    }

    std::cout << "REFRACTOR VFS PASS " << checks << " checks\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "REFRACTOR VFS FAIL: " << e.what() << "\n";
    return 1;
}
