#include "portal_hub.h"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void require(bool cond, const std::string& msg) {
    if (!cond) throw std::runtime_error(msg);
}

MenuPointerEvent clickAt(int px, int py) {
    MenuPointerEvent e;
    e.u = float(px) / float(refractor::portal::PortalHub::kWidth);
    e.v = float(py) / float(refractor::portal::PortalHub::kHeight);
    e.moved = true;
    e.pressed = true;
    return e;
}
} // namespace

int main(int argc, char** argv) try {
    using namespace refractor;
    using namespace refractor::portal;
    int checks = 0;

    PortalHub hub;

    // Seed synthetic catalogs for deterministic offline CTest.
    std::vector<MapCatalogEntry> bf2Maps;
    for (const char* name : {"Strike_at_Karkand", "Gulf_of_Oman", "Wake_Island_2007"}) {
        MapCatalogEntry m;
        m.game = RefractorGame::BF2; m.folder = name; m.displayName = name;
        m.modes = {{"sp1", 16}, {"gpm_cq", 16}}; m.supportsSingleplayer = true;
        bf2Maps.push_back(m);
    }
    std::vector<MapCatalogEntry> bf2142Maps;
    for (const char* name : {"Suez_Canal", "Camp_Gibraltar", "Fall_of_Berlin", "Minsk", "Verdun", "Cerbere_Landing", "Tunis_Harbor", "Belgrade"}) {
        MapCatalogEntry m;
        m.game = RefractorGame::BF2142; m.folder = name; m.displayName = name;
        m.modes = {{"gpm_sp", 16}, {"gpm_ti", 48}}; m.supportsSingleplayer = true; m.supportsTitan = true;
        bf2142Maps.push_back(m);
    }
    hub.setCatalog(RefractorGame::BF2, bf2Maps);
    hub.setCatalog(RefractorGame::BF2142, bf2142Maps);

    // 1. Render initial BF2 Portal canvas and verify non-empty RGBA buffer.
    const auto& bf2Canvas = hub.renderCanvas();
    require(bf2Canvas.size() == size_t(PortalHub::kWidth) * PortalHub::kHeight * 4, "Canvas size matches 1280x720 RGBA"); ++checks;
    std::size_t brightPixels = 0;
    for (size_t i = 0; i < bf2Canvas.size(); i += 4) {
        if (bf2Canvas[i] > 180 || bf2Canvas[i + 1] > 180 || bf2Canvas[i + 2] > 180) ++brightPixels;
    }
    require(brightPixels > 25000, "Portal canvas renders visible text and buttons"); ++checks;

    // 2. Click Classic BF2 Flash Menu button on BF2 tab (x=680..1240, y=470..528).
    auto classicAct = hub.pointer(clickAt(900, 495));
    require(classicAct.kind == PortalActionKind::OpenClassicBf2Menu, "Classic BF2 Flash Menu toggle works"); ++checks;

    // 3. Click VR Settings button (x=980..1240, y=26..88).
    auto vrAct = hub.pointer(clickAt(1080, 55));
    require(vrAct.kind == PortalActionKind::OpenVrSettings, "VR Settings button opens settings panel"); ++checks;

    // 4. Switch to Battlefield 2142 tab (x=360..700, y=26..88).
    hub.pointer(clickAt(500, 55));
    require(hub.activeGame() == RefractorGame::BF2142, "Tab click switches to BF2142"); ++checks;

    // 5. Theme blends smoothly toward BF2142 arctic cyan & reveals walkers.
    PortalTheme theme{};
    for (int i = 0; i < 30; ++i) theme = hub.stepTheme(0.05f);
    require(theme.walkerVisible > 0.9f && theme.gridAccent[2] > theme.gridAccent[0], "Theme shifts to BF2142 arctic hangar"); ++checks;

    // 6. Scroll map list, select 2nd map, cycle mode to Titan gpm_ti, toggle team to PAC (1), toggle Heavy Armor, and launch!
    hub.scrollMaps(1);
    require(hub.selectedMapIndex() == 1, "Map scroll advances selection"); ++checks;
    hub.pointer(clickAt(900, 285)); // Cycle Mode -> gpm_ti
    require(hub.selectedMode() == "gpm_ti", "Mode cycles to Titan gpm_ti"); ++checks;
    hub.pointer(clickAt(900, 355)); // Toggle Team -> 1 (PAC)
    require(hub.selectedTeam() == 1, "Team toggles to PAC (1)"); ++checks;
    hub.pointer(clickAt(900, 425)); // Cycle Kit
    hub.pointer(clickAt(900, 495)); // Toggle Heavy Armor
    require(hub.heavyArmor(), "BF2142 Heavy Armor toggle works"); ++checks;

    auto launchAct = hub.pointer(clickAt(900, 595)); // Launch Match
    require(launchAct.kind == PortalActionKind::LaunchMatch &&
            launchAct.launch.game == RefractorGame::BF2142 &&
            launchAct.launch.mapFolder == "Camp_Gibraltar" &&
            launchAct.launch.mode == "gpm_ti" &&
            launchAct.launch.size == 48 &&
            launchAct.launch.team == 1 &&
            launchAct.launch.heavyArmor,
            "Portal emits complete BF2142 launch request"); ++checks;

    const auto& bf2142Canvas = hub.renderCanvas();
    require(bf2142Canvas.size() == size_t(PortalHub::kWidth) * PortalHub::kHeight * 4 && hub.canvasSerial() >= 2,
            "BF2142 Portal canvas re-renders cleanly"); ++checks;

    // Optional check against an exported portal-walkers.bfls file.
    if (argc >= 3 && std::string_view(argv[1]) == "--walkers") {
        auto pack = PortalWalkerPack::load(argv[2]);
        require(pack.has_value() && pack->walkers.size() == 2, "Load exported 2-walker BFLS0002 pack"); ++checks;
        require(pack->walkers[0].id == "us_heavy_mech" && pack->walkers[1].id == "as_heavy_mech",
                "Riesig & Bogatyr walkers present in portal pack"); ++checks;
        std::cout << "PORTAL WALKERS LIVE: " << pack->walkers[0].id << " (" << pack->walkers[0].indices.size() / 3
                  << " tris), " << pack->walkers[1].id << " (" << pack->walkers[1].indices.size() / 3 << " tris)\n";
    }

    std::cout << "PORTAL HUB PASS " << checks << " checks\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << "PORTAL HUB FAIL: " << e.what() << "\n";
    return 1;
}
