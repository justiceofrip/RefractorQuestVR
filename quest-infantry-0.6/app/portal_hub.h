#pragma once
#include "game_profile.h"
#include "menu_controls.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace refractor::portal {

struct PortalVertex {
    float p[3];
    float n[3];
    float uv[2];
};

struct PortalWalkerMesh {
    std::string id;
    float xOffset = 0.f;
    float yawDeg = 0.f;
    std::vector<PortalVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct PortalWalkerPack {
    std::vector<PortalWalkerMesh> walkers;
    static std::optional<PortalWalkerPack> load(const std::filesystem::path& file);
};

struct PortalLaunchRequest {
    RefractorGame game = RefractorGame::BF2;
    std::string mapFolder;
    std::string mode = "sp1";
    int size = 16;
    int team = 2;
    int kitIndex = 2;
    bool heavyArmor = false;
};

enum class PortalActionKind : unsigned {
    None = 0,
    LaunchMatch,
    OpenClassicBf2Menu,
    OpenVrSettings,
};

struct PortalAction {
    PortalActionKind kind = PortalActionKind::None;
    PortalLaunchRequest launch;
};

struct PortalTheme {
    float skyTop[3]{};
    float skyHorizon[3]{};
    float gridAccent[3]{};
    float walkerVisible = 0.f;
};

class PortalHub {
public:
    static constexpr int kWidth = 1280;
    static constexpr int kHeight = 720;

    PortalHub();

    // Load available BF2 & BF2142 maps from prepared Quest app data directory (or PC staging dir).
    void loadFromDataDirectory(const std::filesystem::path& dataDir);
    // Directly populate catalogs (useful for unit tests or live PC discovery).
    void setCatalog(RefractorGame game, std::vector<MapCatalogEntry> entries);

    void selectGame(RefractorGame game);
    RefractorGame activeGame() const { return activeGame_; }
    const std::vector<MapCatalogEntry>& mapsFor(RefractorGame game) const;
    int selectedMapIndex() const;
    int selectedTeam() const { return team_; }
    int selectedKit() const { return kit_; }
    bool heavyArmor() const { return heavyArmor_; }
    std::string selectedMode() const;

    // Advance smooth hangar theme transition and return current 3D backdrop theme.
    PortalTheme stepTheme(float dt);

    // Handle Quest VR laser pointer events (normalized u,v in [0..1]) or thumbstick navigation.
    PortalAction pointer(const MenuPointerEvent& event);
    void scrollMaps(int delta);
    PortalAction launchSelected();

    // Render the 1280x720 RGBA8 Portal Console canvas (cached until dirty).
    const std::vector<std::uint8_t>& renderCanvas();
    std::uint64_t canvasSerial() const { return serial_; }

private:
    struct Rect { int x, y, w, h; };
    struct Button {
        Rect rect;
        std::string label;
        int id = 0;
        bool active = false;
        bool primary = false;
    };

    enum ButtonId : int {
        BtnTabBf2 = 1,
        BtnTabBf2142 = 2,
        BtnVrSettings = 3,
        BtnScrollUp = 4,
        BtnScrollDown = 5,
        BtnCycleMode = 6,
        BtnToggleTeam = 7,
        BtnCycleKit = 8,
        BtnToggleArmor = 9,
        BtnLaunch = 10,
        BtnClassicBf2 = 11,
        BtnMapBase = 100,
    };

    void rebuildLayout();
    void fillRect(int x, int y, int w, int h, std::uint32_t rgba);
    void strokeRect(int x, int y, int w, int h, int thickness, std::uint32_t rgba);
    void drawText(int x, int y, int scale, std::string_view text, std::uint32_t rgba);

    RefractorGame activeGame_ = RefractorGame::BF2;
    std::array<std::vector<MapCatalogEntry>, 2> catalogs_;
    std::array<int, 2> selectedMap_{0, 0};
    std::array<int, 2> scrollOffset_{0, 0};
    std::array<int, 2> modeCursor_{0, 0};
    int team_ = 2;
    int kit_ = 2;
    bool heavyArmor_ = false;
    float themeBlend_ = 0.f; // 0 = BF2 amber, 1 = BF2142 arctic cyan
    int hoveredButton_ = 0;
    bool dirty_ = true;
    std::uint64_t serial_ = 0;
    std::vector<Button> buttons_;
    std::vector<std::uint8_t> canvas_;
};

} // namespace refractor::portal
