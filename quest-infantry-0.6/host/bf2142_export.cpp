// Standalone BF2142 Quest Asset & Portal Walker Hangar Exporter.
// Reads owner-local BF2142 archives dynamically via ClientArchives.con / ServerArchives.con
// and outputs compact standalone level metadata + portal walker display geometry.
#include "bf2142_systems.h"
#include "game_profile.h"
#include "obf2/level/gameplay.h"
#include "obf2/level/level.h"
#include "obf2/mesh/bf2_mesh.h"
#include "obf2/session/remote_world.h"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct PortalVertex {
    float p[3];
    float n[3];
    float uv[2];
};

// Export articulated L-5 Riesig & T-39 Bogatyr walker meshes from owned Vehicles_client.zip
// into a compact BFLS0002 binary display pack for the 3D OpenXR Portal Hub.
bool exportWalkerLobby(obf2::FileSystem& fs, const std::filesystem::path& outFile) {
    struct WalkerEntry {
        const char* id;
        const char* meshPath;
        float xOffset;
        float yawDeg;
    };
    static constexpr WalkerEntry kWalkers[] = {
        {"us_heavy_mech", "objects/vehicles/us_heavy_mech/meshes/us_heavy_mech.bundledmesh", -4.2f, 22.f},
        {"as_heavy_mech", "objects/vehicles/as_heavy_mech/meshes/as_heavy_mech.bundledmesh", 4.2f, -22.f},
    };

    std::filesystem::create_directories(outFile.parent_path());
    std::ofstream out(outFile, std::ios::binary);
    if (!out) return false;
    const char magic[8] = {'B', 'F', 'L', 'S', '0', '0', '0', '2'};
    out.write(magic, 8);
    const std::uint32_t walkerCount = 2;
    out.write(reinterpret_cast<const char*>(&walkerCount), sizeof(walkerCount));

    std::uint64_t totalTriangles = 0;
    for (const auto& w : kWalkers) {
        auto bytes = fs.read(w.meshPath);
        if (!bytes) throw std::runtime_error(std::string("Missing BF2142 walker mesh: ") + w.meshPath);
        std::string err;
        auto parsed = obf2::mesh::load(*bytes, obf2::mesh::Kind::Bundled, &err);
        if (!parsed) throw std::runtime_error("Failed to parse walker mesh " + std::string(w.id) + ": " + err);

        // Prefer geom 1 / lod 0 (3P exterior) with fallback to geom 0 / lod 0.
        const std::size_t geom = parsed->geometries.size() > 1 ? 1 : 0;
        auto extracted = obf2::mesh::extract(*parsed, geom, 0, &err);
        if (!extracted) extracted = obf2::mesh::extract(*parsed, 0, 0, &err);
        if (!extracted) throw std::runtime_error("Failed to extract walker geom " + std::string(w.id) + ": " + err);
        obf2::mesh::compactVertices(*extracted);

        std::vector<PortalVertex> verts;
        verts.reserve(extracted->vertices.size());
        for (const auto& v : extracted->vertices) {
            verts.push_back({{v.position.x, v.position.y, v.position.z},
                             {v.normal.x, v.normal.y, v.normal.z},
                             {v.uv[0], v.uv[1]}});
        }

        const std::uint32_t nameLen = std::uint32_t(std::strlen(w.id));
        const std::uint32_t vCount = std::uint32_t(verts.size());
        const std::uint32_t iCount = std::uint32_t(extracted->indices.size());
        out.write(reinterpret_cast<const char*>(&nameLen), 4);
        out.write(w.id, nameLen);
        out.write(reinterpret_cast<const char*>(&w.xOffset), 4);
        out.write(reinterpret_cast<const char*>(&w.yawDeg), 4);
        out.write(reinterpret_cast<const char*>(&vCount), 4);
        out.write(reinterpret_cast<const char*>(&iCount), 4);
        out.write(reinterpret_cast<const char*>(verts.data()), verts.size() * sizeof(PortalVertex));
        out.write(reinterpret_cast<const char*>(extracted->indices.data()), extracted->indices.size() * sizeof(std::uint32_t));
        totalTriangles += iCount / 3;
    }
    std::cout << "EXPORTED BF2142 Portal Walker Hangar (" << outFile.string()
              << "): 2 walkers, " << totalTriangles << " triangles\n";
    return true;
}

void exportMapPack(obf2::FileSystem& fs, const std::filesystem::path& modDir,
                   const std::string& levelName, const std::filesystem::path& outDir) {
    std::string err;
    if (!obf2::level::mountLevel(fs, modDir, levelName, &err)) {
        throw std::runtime_error("Could not mount BF2142 level " + levelName + ": " + err);
    }
    auto level = obf2::level::loadLevel(fs, levelName, &err);
    if (!level) throw std::runtime_error("Could not load BF2142 level " + levelName + ": " + err);
    auto gameplay = obf2::level::loadBestGameplayObjects(fs, levelName, "gpm_sp", 16, &err);
    if (!gameplay) throw std::runtime_error("Could not load BF2142 gameplay for " + levelName + ": " + err);
    auto titan = obf2::level::loadGameplayObjects(fs, levelName, "gpm_ti", 48, nullptr);

    std::filesystem::create_directories(outDir);

    // Write compact heightmap + terrain metadata pack (BF2142 standalone map descriptor).
    const auto heightFile = outDir / (levelName + ".bf2142map");
    {
        std::ofstream bin(heightFile, std::ios::binary);
        const char magic[8] = {'B', 'F', '2', '1', '4', '2', 'M', '1'};
        const std::uint32_t size = std::uint32_t(level->primary.size);
        const float cell = level->primary.scale.x;
        const float seaLevel = level->terrain.seaLevel;
        const std::uint32_t cpCount = std::uint32_t(gameplay->controlPoints.size());
        const std::uint32_t spawnerCount = std::uint32_t(gameplay->spawners.size());
        const std::uint32_t staticCount = std::uint32_t(level->objects.size());
        bin.write(magic, 8);
        bin.write(reinterpret_cast<const char*>(&size), 4);
        bin.write(reinterpret_cast<const char*>(&cell), 4);
        bin.write(reinterpret_cast<const char*>(&seaLevel), 4);
        bin.write(reinterpret_cast<const char*>(&cpCount), 4);
        bin.write(reinterpret_cast<const char*>(&spawnerCount), 4);
        bin.write(reinterpret_cast<const char*>(&staticCount), 4);
        bin.write(reinterpret_cast<const char*>(level->heights.data()), level->heights.size() * sizeof(float));
    }

    // Write clean JSON manifest for the Unified Portal & Quest runtime.
    const auto metaFile = outDir / (levelName + ".json");
    {
        std::ofstream js(metaFile);
        js << "{\n"
           << "  \"game\": \"bf2142\",\n"
           << "  \"level\": \"" << levelName << "\",\n"
           << "  \"mode\": \"" << gameplay->gameMode << "\",\n"
           << "  \"size\": " << gameplay->size << ",\n"
           << "  \"hasTitan\": " << (titan.has_value() ? "true" : "false") << ",\n"
           << "  \"heightmapSize\": " << level->primary.size << ",\n"
           << "  \"cellScale\": " << level->primary.scale.x << ",\n"
           << "  \"seaLevel\": " << level->terrain.seaLevel << ",\n"
           << "  \"controlPoints\": " << gameplay->controlPoints.size() << ",\n"
           << "  \"spawnPoints\": " << gameplay->spawnPoints.size() << ",\n"
           << "  \"vehicleSpawners\": " << gameplay->spawners.size() << ",\n"
           << "  \"staticObjects\": " << level->objects.size() << ",\n"
           << "  \"team1\": \"" << (level->teamNames[1].empty() ? "PAC" : level->teamNames[1]) << "\",\n"
           << "  \"team2\": \"" << (level->teamNames[2].empty() ? "EU" : level->teamNames[2]) << "\",\n"
           << "  \"useColdBreath\": " << (level->useColdBreath ? "true" : "false") << "\n"
           << "}\n";
    }
    std::cout << "EXPORTED BF2142 Map " << levelName
              << " mode=" << gameplay->gameMode << "/" << gameplay->size
              << " terrain=" << level->primary.size << "x" << level->primary.size
              << " statics=" << level->objects.size()
              << " CPs=" << gameplay->controlPoints.size()
              << " spawners=" << gameplay->spawners.size()
              << " titan=" << (titan.has_value() ? "yes" : "no") << "\n";
}

} // namespace

int main(int argc, char** argv) try {
    if (argc < 3) {
        std::cerr << "Usage:\n"
                  << "  bf2142_export <BF2142_DIR> <OUT_DIR> [--walkers-only | --level <LevelName>]\n";
        return 2;
    }
    auto resolved = refractor::resolveModDirectory(argv[1]);
    if (!resolved || resolved->first != refractor::RefractorGame::BF2142) {
        throw std::runtime_error("Path is not a Battlefield 2142 installation: " + std::string(argv[1]));
    }
    const std::filesystem::path modDir = resolved->second;
    const std::filesystem::path outDir = argv[2];

    obf2::FileSystem fs;
    std::vector<std::string> warnings;
    const int mounted = refractor::mountRefractorMod(fs, modDir, true, true, &warnings);
    if (mounted < 10) throw std::runtime_error("Too few BF2142 archives mounted (" + std::to_string(mounted) + ")");

    bool walkersOnly = false;
    std::vector<std::string> levels;
    for (int i = 3; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--walkers-only") walkersOnly = true;
        else if (arg == "--level" && i + 1 < argc) levels.push_back(argv[++i]);
    }

    exportWalkerLobby(fs, outDir / "portal-walkers.bfls");
    if (!walkersOnly) {
        if (levels.empty()) {
            // Default to flagship stock SP + Titan maps if present.
            for (const char* def : {"Suez_Canal", "Camp_Gibraltar", "Fall_of_Berlin", "Minsk", "Verdun"}) {
                if (std::filesystem::is_regular_file(modDir / "Levels" / def / "server.zip")) {
                    levels.push_back(def);
                }
            }
        }
        for (const auto& lvl : levels) {
            exportMapPack(fs, modDir, lvl, outDir / "maps");
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "BF2142 EXPORT ERROR: " << e.what() << "\n";
    return 1;
}
