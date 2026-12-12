#pragma once
#include "obf2/core/path.h"
#include "obf2/vfs/filesystem.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace refractor {

enum class RefractorGame : unsigned {
    BF2 = 0,
    BF2142 = 1,
};

enum class MenuFrontendKind : unsigned {
    RuffleFlash = 0, // BF2 original SWF menu (optional in Portal)
    NativePortal = 1, // Unified 3D OpenXR Portal (mandatory for BF2142 .dfm, optional for BF2)
};

struct MapCatalogEntry {
    RefractorGame game = RefractorGame::BF2;
    std::string folder;
    std::string displayName;
    std::string description;
    std::vector<std::pair<std::string, int>> modes; // e.g. {"gpm_sp", 16}, {"gpm_ti", 48}
    bool supportsSingleplayer = false;
    bool supportsTitan = false;
    bool preparedOnDevice = false;
};

struct GameProfile {
    RefractorGame game = RefractorGame::BF2;
    std::string id;           // "bf2" | "bf2142"
    std::string displayTitle; // "Battlefield 2" | "Battlefield 2142"
    std::string modFolder;    // "bf2" | "bf2142"
    int kitsPerTeam = 7;
    std::vector<std::string> defaultKitLabels;
    std::string defaultTeam1Name;
    std::string defaultTeam2Name;
    std::string preferredSpMode;
    MenuFrontendKind defaultMenu = MenuFrontendKind::NativePortal;
    bool splitCategoryArchives = false; // true for BF2142 (Objects/*_client.zip + Objects/*_server.zip + Sound_*.zip)
    bool hasHeavyArmorVariant = false;  // true for BF2142 5-arg gameLogic.setKit
    bool hasUnlockTree = false;         // true for BF2142 ItemContainer Unlock*
    bool hasTitanMode = false;          // true for BF2142 gpm_ti

    static GameProfile bf2() {
        GameProfile p;
        p.game = RefractorGame::BF2;
        p.id = "bf2";
        p.displayTitle = "Battlefield 2";
        p.modFolder = "bf2";
        p.kitsPerTeam = 7;
        p.defaultKitLabels = {"Special Forces", "Sniper", "Assault", "Support", "Engineer", "Medic", "Anti-Tank"};
        p.defaultTeam1Name = "MEC";
        p.defaultTeam2Name = "US";
        p.preferredSpMode = "sp1";
        p.defaultMenu = MenuFrontendKind::NativePortal;
        p.splitCategoryArchives = false;
        p.hasHeavyArmorVariant = false;
        p.hasUnlockTree = false;
        p.hasTitanMode = false;
        return p;
    }

    static GameProfile bf2142() {
        GameProfile p;
        p.game = RefractorGame::BF2142;
        p.id = "bf2142";
        p.displayTitle = "Battlefield 2142";
        p.modFolder = "bf2142";
        p.kitsPerTeam = 4;
        p.defaultKitLabels = {"Recon", "Assault", "Engineer", "Support"};
        p.defaultTeam1Name = "PAC";
        p.defaultTeam2Name = "EU";
        p.preferredSpMode = "gpm_sp";
        p.defaultMenu = MenuFrontendKind::NativePortal;
        p.splitCategoryArchives = true;
        p.hasHeavyArmorVariant = true;
        p.hasUnlockTree = true;
        p.hasTitanMode = true;
        return p;
    }

    static GameProfile forGame(RefractorGame g) {
        return g == RefractorGame::BF2142 ? bf2142() : bf2();
    }
};

// Detect whether a mod directory (or game root containing mods/bf2 or mods/bf2142) is BF2 or BF2142.
inline std::optional<std::pair<RefractorGame, std::filesystem::path>> resolveModDirectory(
    const std::filesystem::path& inputPath) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir = fs::weakly_canonical(inputPath, ec);
    if (ec || !fs::is_directory(dir, ec)) return std::nullopt;

    if (fs::is_directory(dir / "mods" / "bf2142", ec)) {
        return std::pair{RefractorGame::BF2142, dir / "mods" / "bf2142"};
    }
    if (fs::is_directory(dir / "Battlefield 2142 Deluxe" / "mods" / "bf2142", ec)) {
        return std::pair{RefractorGame::BF2142, dir / "Battlefield 2142 Deluxe" / "mods" / "bf2142"};
    }
    if (fs::is_directory(dir / "mods" / "bf2", ec)) {
        return std::pair{RefractorGame::BF2, dir / "mods" / "bf2"};
    }

    // Direct mod folder check.
    if (fs::is_regular_file(dir / "Objects" / "Vehicles_server.zip", ec) ||
        fs::is_regular_file(dir / "Sound_client.zip", ec)) {
        return std::pair{RefractorGame::BF2142, dir};
    }
    if (fs::is_regular_file(dir / "Objects_server.zip", ec) ||
        fs::is_regular_file(dir / "Objects_client.zip", ec)) {
        return std::pair{RefractorGame::BF2, dir};
    }
    return std::nullopt;
}

// Mount all Refractor 2 mod archives dynamically via ServerArchives.con & ClientArchives.con.
// Works seamlessly for both BF2 (monolithic Objects_*.zip + Booster_*.zip) and
// BF2142 (10 split Objects/*_*.zip + *_bp1_*.zip + Sound_*.zip).
inline int mountRefractorMod(obf2::FileSystem& fs, const std::filesystem::path& modDir,
                             bool mountServer = true, bool mountClient = true,
                             std::vector<std::string>* warnings = nullptr) {
    int count = 0;
    if (mountServer && std::filesystem::is_regular_file(modDir / "ServerArchives.con")) {
        count += obf2::mountArchivesFromCon(fs, modDir, modDir / "ServerArchives.con", warnings);
    }
    if (mountClient && std::filesystem::is_regular_file(modDir / "ClientArchives.con")) {
        count += obf2::mountArchivesFromCon(fs, modDir, modDir / "ClientArchives.con", warnings);
    }
    // Mount loose mod directory last so unpacked overrides win, matching Refractor 2 semantics.
    fs.mountDirectory(modDir, "");
    return count;
}

namespace detail {
inline std::string extractXmlTag(std::string_view xml, std::string_view tag) {
    const std::string open = "<" + std::string(tag) + ">";
    const std::string close = "</" + std::string(tag) + ">";
    auto a = xml.find(open);
    if (a == std::string_view::npos) return {};
    a += open.size();
    auto b = xml.find(close, a);
    if (b == std::string_view::npos) return {};
    std::string out(xml.substr(a, b - a));
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.front()))) out.erase(out.begin());
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    return out;
}
} // namespace detail

// Scan <modDir>/Levels/* and build a clean map catalog from Info/<folder>.desc files.
inline std::vector<MapCatalogEntry> discoverInstalledMaps(const std::filesystem::path& modDir,
                                                          RefractorGame game) {
    namespace fs = std::filesystem;
    std::vector<MapCatalogEntry> maps;
    std::error_code ec;
    const fs::path levelsDir = modDir / "Levels";
    if (!fs::is_directory(levelsDir, ec)) return maps;

    for (const auto& entry : fs::directory_iterator(levelsDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        const std::string folder = entry.path().filename().string();
        if (!fs::is_regular_file(entry.path() / "server.zip", ec) ||
            !fs::is_regular_file(entry.path() / "client.zip", ec)) {
            continue;
        }
        MapCatalogEntry item;
        item.game = game;
        item.folder = folder;
        item.displayName = folder;
        std::replace(item.displayName.begin(), item.displayName.end(), '_', ' ');

        // Locate .desc file case-insensitively inside Info/.
        const fs::path infoDir = entry.path() / "Info";
        if (fs::is_directory(infoDir, ec)) {
            for (const auto& f : fs::directory_iterator(infoDir, ec)) {
                if (!f.is_regular_file(ec)) continue;
                std::string ext = f.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(),
                               [](unsigned char c) { return char(std::tolower(c)); });
                if (ext != ".desc") continue;
                std::ifstream in(f.path());
                if (!in) continue;
                std::string xml((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                const std::string parsedName = detail::extractXmlTag(xml, "name");
                if (!parsedName.empty()) item.displayName = parsedName;
                item.description = detail::extractXmlTag(xml, "briefing");
                // Parse <mode type="gpm_sp"> ... <maptype players="16" ...>
                size_t pos = 0;
                while ((pos = xml.find("<mode ", pos)) != std::string::npos) {
                    const size_t typePos = xml.find("type=\"", pos);
                    const size_t endMode = xml.find("</mode>", pos);
                    if (typePos == std::string::npos || endMode == std::string::npos || typePos > endMode) break;
                    const size_t typeEnd = xml.find('"', typePos + 6);
                    if (typeEnd == std::string::npos) break;
                    std::string modeName = xml.substr(typePos + 6, typeEnd - (typePos + 6));
                    size_t pPos = typeEnd;
                    while ((pPos = xml.find("players=\"", pPos)) != std::string::npos && pPos < endMode) {
                        const size_t pEnd = xml.find('"', pPos + 9);
                        if (pEnd == std::string::npos) break;
                        const int players = std::atoi(xml.substr(pPos + 9, pEnd - (pPos + 9)).c_str());
                        if (players > 0) {
                            item.modes.emplace_back(modeName, players);
                            if (modeName == "sp1" || modeName == "sp2" || modeName == "sp3" ||
                                modeName == "gpm_sp" || modeName == "gpm_coop") {
                                item.supportsSingleplayer = true;
                            }
                            if (modeName == "gpm_ti") item.supportsTitan = true;
                        }
                        pPos = pEnd;
                    }
                    pos = endMode + 7;
                }
                break;
            }
        }
        maps.push_back(std::move(item));
    }
    std::sort(maps.begin(), maps.end(), [](const MapCatalogEntry& a, const MapCatalogEntry& b) {
        return a.folder < b.folder;
    });
    return maps;
}

} // namespace refractor
