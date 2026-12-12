#include "portal_hub.h"
#include "installed_maps.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

namespace refractor::portal {
namespace {

// Compact 5x7 ASCII bitmap glyphs (columns LSB-to-MSB top-to-bottom) for zero-dependency Quest UI text.
struct Glyph5x7 { char ch; std::uint8_t rows[7]; };
constexpr Glyph5x7 kFont[] = {
    {'A', {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'B', {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
    {'C', {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}}, {'D', {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}},
    {'E', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
    {'G', {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}}, {'H', {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'I', {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}}, {'J', {0x07,0x02,0x02,0x02,0x12,0x12,0x0C}},
    {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}}, {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
    {'M', {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
    {'O', {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'P', {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
    {'Q', {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}}, {'R', {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
    {'S', {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}}, {'T', {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'V', {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
    {'W', {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}}, {'X', {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    {'Y', {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}}, {'Z', {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
    {'0', {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1', {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
    {'2', {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}}, {'3', {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}},
    {'4', {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5', {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
    {'6', {0x0E,0x10,0x1E,0x11,0x11,0x11,0x0E}}, {'7', {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
    {'8', {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}}, {'9', {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
    {'-', {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}}, {':', {0x00,0x04,0x04,0x00,0x04,0x04,0x00}},
    {'/', {0x01,0x02,0x02,0x04,0x08,0x08,0x10}}, {'.', {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}},
    {'+', {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}}, {'(', {0x02,0x04,0x08,0x08,0x08,0x04,0x02}},
    {')', {0x08,0x04,0x02,0x02,0x02,0x04,0x08}}, {'[', {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}},
    {']', {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}}, {'_', {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}},
    {'<', {0x02,0x04,0x08,0x10,0x08,0x04,0x02}}, {'>', {0x08,0x04,0x02,0x01,0x02,0x04,0x08}},
    {'^', {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}}, {'v', {0x00,0x00,0x00,0x00,0x11,0x0A,0x04}},
};

const std::uint8_t* lookupGlyph(char raw) {
    const char up = (raw == 'v') ? 'v' : char(std::toupper(static_cast<unsigned char>(raw)));
    for (const auto& g : kFont) if (g.ch == up) return g.rows;
    return nullptr;
}

constexpr std::uint32_t rgbaColor(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    return std::uint32_t(r) | (std::uint32_t(g) << 8) | (std::uint32_t(b) << 16) | (std::uint32_t(a) << 24);
}

std::string jsonField(std::string_view text, std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    auto p = text.find(needle);
    if (p == std::string_view::npos) return {};
    p = text.find(':', p + needle.size());
    if (p == std::string_view::npos) return {};
    ++p;
    while (p < text.size() && std::isspace(static_cast<unsigned char>(text[p]))) ++p;
    if (p >= text.size()) return {};
    if (text[p] == '"') {
        auto end = text.find('"', p + 1);
        return end == std::string_view::npos ? std::string{} : std::string(text.substr(p + 1, end - p - 1));
    }
    auto end = text.find_first_of(",}\r\n", p);
    std::string val(text.substr(p, end == std::string_view::npos ? std::string_view::npos : end - p));
    while (!val.empty() && std::isspace(static_cast<unsigned char>(val.back()))) val.pop_back();
    return val;
}

} // namespace

std::optional<PortalWalkerPack> PortalWalkerPack::load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    char magic[8]{};
    in.read(magic, 8);
    if (!in || std::memcmp(magic, "BFLS0002", 8) != 0) return std::nullopt;
    std::uint32_t count = 0;
    in.read(reinterpret_cast<char*>(&count), 4);
    if (!in || count == 0 || count > 16) return std::nullopt;
    PortalWalkerPack pack;
    pack.walkers.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        PortalWalkerMesh mesh;
        std::uint32_t nameLen = 0, vCount = 0, iCount = 0;
        in.read(reinterpret_cast<char*>(&nameLen), 4);
        if (!in || nameLen == 0 || nameLen > 128) return std::nullopt;
        mesh.id.resize(nameLen);
        in.read(mesh.id.data(), nameLen);
        in.read(reinterpret_cast<char*>(&mesh.xOffset), 4);
        in.read(reinterpret_cast<char*>(&mesh.yawDeg), 4);
        in.read(reinterpret_cast<char*>(&vCount), 4);
        in.read(reinterpret_cast<char*>(&iCount), 4);
        if (!in || vCount == 0 || vCount > 500000 || iCount == 0 || iCount > 1500000) return std::nullopt;
        mesh.vertices.resize(vCount);
        mesh.indices.resize(iCount);
        in.read(reinterpret_cast<char*>(mesh.vertices.data()), vCount * sizeof(PortalVertex));
        in.read(reinterpret_cast<char*>(mesh.indices.data()), iCount * sizeof(std::uint32_t));
        if (!in) return std::nullopt;
        pack.walkers.push_back(std::move(mesh));
    }
    return pack;
}

PortalHub::PortalHub() : canvas_(size_t(kWidth) * kHeight * 4, 0) {}

void PortalHub::loadFromDataDirectory(const std::filesystem::path& dataDir) {
    // 1. Discover prepared BF2 maps via installed-maps.txt (standard BF2 Quest catalog).
    std::vector<MapCatalogEntry> bf2Maps;
    const installed_maps::Inventory inv(dataDir);
    for (const auto& lvl : preparedLevels) {
        if (inv.available(lvl)) {
            MapCatalogEntry e;
            e.game = RefractorGame::BF2;
            e.folder = lvl.folder;
            e.displayName = lvl.folder;
            std::replace(e.displayName.begin(), e.displayName.end(), '_', ' ');
            e.modes = {{"sp1", 16}, {"gpm_cq", 16}};
            e.supportsSingleplayer = true;
            e.preparedOnDevice = true;
            bf2Maps.push_back(std::move(e));
        }
    }
    setCatalog(RefractorGame::BF2, std::move(bf2Maps));

    // 2. Discover prepared BF2142 maps from <dataDir>/bf2142/maps/*.json.
    std::vector<MapCatalogEntry> bf2142Maps;
    std::error_code ec;
    const auto mapDir = dataDir / "bf2142" / "maps";
    if (std::filesystem::is_directory(mapDir, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(mapDir, ec)) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;
            std::ifstream in(entry.path());
            if (!in) continue;
            std::string js((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            MapCatalogEntry m;
            m.game = RefractorGame::BF2142;
            m.folder = jsonField(js, "level");
            if (m.folder.empty()) m.folder = entry.path().stem().string();
            m.displayName = m.folder;
            std::replace(m.displayName.begin(), m.displayName.end(), '_', ' ');
            const std::string mode = jsonField(js, "mode");
            const int size = std::max(16, std::atoi(jsonField(js, "size").c_str()));
            m.modes.emplace_back(mode.empty() ? "gpm_sp" : mode, size);
            if (jsonField(js, "hasTitan") == "true") {
                m.supportsTitan = true;
                m.modes.emplace_back("gpm_ti", 48);
            }
            m.supportsSingleplayer = true;
            m.preparedOnDevice = true;
            bf2142Maps.push_back(std::move(m));
        }
        std::sort(bf2142Maps.begin(), bf2142Maps.end(), [](const auto& a, const auto& b) {
            return a.folder < b.folder;
        });
    }
    setCatalog(RefractorGame::BF2142, std::move(bf2142Maps));

    // Default to whichever game has installed maps ready.
    if (catalogs_[0].empty() && !catalogs_[1].empty()) selectGame(RefractorGame::BF2142);
}

void PortalHub::setCatalog(RefractorGame game, std::vector<MapCatalogEntry> entries) {
    const unsigned idx = unsigned(game);
    catalogs_[idx] = std::move(entries);
    selectedMap_[idx] = 0;
    scrollOffset_[idx] = 0;
    modeCursor_[idx] = 0;
    dirty_ = true;
}

void PortalHub::selectGame(RefractorGame game) {
    if (activeGame_ == game) return;
    activeGame_ = game;
    const auto profile = GameProfile::forGame(game);
    kit_ = std::clamp(kit_, 0, profile.kitsPerTeam - 1);
    dirty_ = true;
}

const std::vector<MapCatalogEntry>& PortalHub::mapsFor(RefractorGame game) const {
    return catalogs_[unsigned(game)];
}

int PortalHub::selectedMapIndex() const {
    return selectedMap_[unsigned(activeGame_)];
}

std::string PortalHub::selectedMode() const {
    const auto& list = catalogs_[unsigned(activeGame_)];
    const int idx = selectedMap_[unsigned(activeGame_)];
    if (list.empty() || idx < 0 || idx >= int(list.size()) || list[idx].modes.empty()) {
        return GameProfile::forGame(activeGame_).preferredSpMode;
    }
    const auto& modes = list[idx].modes;
    return modes[size_t(modeCursor_[unsigned(activeGame_)]) % modes.size()].first;
}

PortalTheme PortalHub::stepTheme(float dt) {
    const float target = activeGame_ == RefractorGame::BF2142 ? 1.f : 0.f;
    if (std::isfinite(dt) && dt > 0.f) {
        const float alpha = 1.f - std::exp(-std::min(dt, 0.1f) * 5.f);
        themeBlend_ += (target - themeBlend_) * alpha;
    }
    auto mix3 = [&](const float a[3], const float b[3], float out[3]) {
        for (int i = 0; i < 3; ++i) out[i] = a[i] + (b[i] - a[i]) * themeBlend_;
    };
    static constexpr float bf2SkyTop[3]     = {0.06f, 0.05f, 0.04f};
    static constexpr float bf2SkyHoriz[3]   = {0.16f, 0.11f, 0.06f};
    static constexpr float bf2Grid[3]       = {0.95f, 0.62f, 0.18f};
    static constexpr float f2142SkyTop[3]   = {0.03f, 0.06f, 0.10f};
    static constexpr float f2142SkyHoriz[3] = {0.07f, 0.15f, 0.24f};
    static constexpr float f2142Grid[3]     = {0.18f, 0.78f, 0.98f};
    PortalTheme theme;
    mix3(bf2SkyTop, f2142SkyTop, theme.skyTop);
    mix3(bf2SkyHoriz, f2142SkyHoriz, theme.skyHorizon);
    mix3(bf2Grid, f2142Grid, theme.gridAccent);
    theme.walkerVisible = themeBlend_;
    return theme;
}

void PortalHub::scrollMaps(int delta) {
    const unsigned g = unsigned(activeGame_);
    const int n = int(catalogs_[g].size());
    if (n <= 0) return;
    selectedMap_[g] = std::clamp(selectedMap_[g] + delta, 0, n - 1);
    modeCursor_[g] = 0;
    constexpr int kVisibleRows = 7;
    if (selectedMap_[g] < scrollOffset_[g]) scrollOffset_[g] = selectedMap_[g];
    if (selectedMap_[g] >= scrollOffset_[g] + kVisibleRows) scrollOffset_[g] = selectedMap_[g] - kVisibleRows + 1;
    dirty_ = true;
}

PortalAction PortalHub::launchSelected() {
    const unsigned g = unsigned(activeGame_);
    const auto& list = catalogs_[g];
    if (list.empty()) return {};
    const int idx = std::clamp(selectedMap_[g], 0, int(list.size()) - 1);
    const auto& map = list[idx];
    PortalAction act;
    act.kind = PortalActionKind::LaunchMatch;
    act.launch.game = activeGame_;
    act.launch.mapFolder = map.folder;
    if (!map.modes.empty()) {
        const auto& m = map.modes[size_t(modeCursor_[g]) % map.modes.size()];
        act.launch.mode = m.first;
        act.launch.size = m.second;
    } else {
        act.launch.mode = GameProfile::forGame(activeGame_).preferredSpMode;
        act.launch.size = 16;
    }
    act.launch.team = team_;
    act.launch.kitIndex = kit_;
    act.launch.heavyArmor = (activeGame_ == RefractorGame::BF2142) && heavyArmor_;
    return act;
}

void PortalHub::rebuildLayout() {
    buttons_.clear();
    const bool is2142 = (activeGame_ == RefractorGame::BF2142);
    const auto profile = GameProfile::forGame(activeGame_);

    // Top Navigation Bar
    buttons_.push_back({{40, 26, 300, 62}, "BATTLEFIELD 2", BtnTabBf2, !is2142, false});
    buttons_.push_back({{360, 26, 340, 62}, "BATTLEFIELD 2142", BtnTabBf2142, is2142, false});
    buttons_.push_back({{980, 26, 260, 62}, "VR SETTINGS", BtnVrSettings, false, false});

    // Left Column: Map List (7 visible rows)
    const unsigned g = unsigned(activeGame_);
    const auto& list = catalogs_[g];
    constexpr int kVisibleRows = 7;
    const int maxScroll = std::max(0, int(list.size()) - kVisibleRows);
    scrollOffset_[g] = std::clamp(scrollOffset_[g], 0, maxScroll);
    for (int row = 0; row < kVisibleRows; ++row) {
        const int mapIdx = scrollOffset_[g] + row;
        if (mapIdx >= int(list.size())) break;
        std::string label = list[mapIdx].displayName;
        if (label.size() > 26) label = label.substr(0, 24) + "..";
        if (list[mapIdx].supportsTitan) label += " [TI]";
        buttons_.push_back({{40, 152 + row * 66, 540, 56}, label, BtnMapBase + mapIdx, mapIdx == selectedMap_[g], false});
    }
    if (int(list.size()) > kVisibleRows) {
        buttons_.push_back({{590, 152, 54, 90}, "^", BtnScrollUp, false, false});
        buttons_.push_back({{590, 524, 54, 90}, "v", BtnScrollDown, false, false});
    }

    // Right Column: Match Config & Launch Actions
    const std::string modeLbl = "MODE: " + selectedMode();
    const std::string teamLbl = "TEAM: " + (team_ == 1 ? profile.defaultTeam1Name : profile.defaultTeam2Name);
    const std::string kitName = (kit_ >= 0 && kit_ < int(profile.defaultKitLabels.size()))
                                    ? profile.defaultKitLabels[kit_]
                                    : "ASSAULT";
    const std::string kitLbl = "CLASS: " + kitName;

    buttons_.push_back({{680, 260, 560, 58}, modeLbl, BtnCycleMode, false, false});
    buttons_.push_back({{680, 330, 560, 58}, teamLbl, BtnToggleTeam, false, false});
    buttons_.push_back({{680, 400, 560, 58}, kitLbl, BtnCycleKit, false, false});
    if (is2142) {
        buttons_.push_back({{680, 470, 560, 58},
                            heavyArmor_ ? "ARMOR: HEAVY SOLDIER" : "ARMOR: LIGHT SOLDIER",
                            BtnToggleArmor, heavyArmor_, false});
    } else {
        buttons_.push_back({{680, 470, 560, 58}, "CLASSIC BF2 FLASH MENU", BtnClassicBf2, false, false});
    }
    buttons_.push_back({{680, 558, 560, 82},
                        list.empty() ? "NO MAPS IMPORTED YET" : "LAUNCH STANDALONE MATCH",
                        BtnLaunch, false, !list.empty()});
}

PortalAction PortalHub::pointer(const MenuPointerEvent& event) {
    rebuildLayout();
    const int px = int(std::lround(event.u * kWidth));
    const int py = int(std::lround(event.v * kHeight));
    int hitId = 0;
    for (const auto& b : buttons_) {
        if (px >= b.rect.x && px < b.rect.x + b.rect.w &&
            py >= b.rect.y && py < b.rect.y + b.rect.h) {
            hitId = b.id;
            break;
        }
    }
    if (hitId != hoveredButton_) {
        hoveredButton_ = hitId;
        dirty_ = true;
    }
    if (!event.pressed || hitId == 0) return {};

    const unsigned g = unsigned(activeGame_);
    if (hitId == BtnTabBf2) { selectGame(RefractorGame::BF2); return {}; }
    if (hitId == BtnTabBf2142) { selectGame(RefractorGame::BF2142); return {}; }
    if (hitId == BtnVrSettings) return {PortalActionKind::OpenVrSettings, {}};
    if (hitId == BtnClassicBf2) return {PortalActionKind::OpenClassicBf2Menu, {}};
    if (hitId == BtnScrollUp) { scrollMaps(-1); return {}; }
    if (hitId == BtnScrollDown) { scrollMaps(1); return {}; }
    if (hitId == BtnCycleMode) {
        ++modeCursor_[g];
        dirty_ = true;
        return {};
    }
    if (hitId == BtnToggleTeam) {
        team_ = (team_ == 2) ? 1 : 2;
        dirty_ = true;
        return {};
    }
    if (hitId == BtnCycleKit) {
        const int count = GameProfile::forGame(activeGame_).kitsPerTeam;
        kit_ = (kit_ + 1) % std::max(1, count);
        dirty_ = true;
        return {};
    }
    if (hitId == BtnToggleArmor) {
        heavyArmor_ = !heavyArmor_;
        dirty_ = true;
        return {};
    }
    if (hitId == BtnLaunch) return launchSelected();
    if (hitId >= BtnMapBase) {
        const int idx = hitId - BtnMapBase;
        if (idx >= 0 && idx < int(catalogs_[g].size())) {
            selectedMap_[g] = idx;
            modeCursor_[g] = 0;
            dirty_ = true;
        }
    }
    return {};
}

void PortalHub::fillRect(int x, int y, int w, int h, std::uint32_t rgba) {
    const int x0 = std::max(0, x), y0 = std::max(0, y);
    const int x1 = std::min(kWidth, x + w), y1 = std::min(kHeight, y + h);
    for (int row = y0; row < y1; ++row) {
        auto* dst = canvas_.data() + size_t(row * kWidth + x0) * 4;
        for (int col = x0; col < x1; ++col, dst += 4) {
            std::memcpy(dst, &rgba, 4);
        }
    }
}

void PortalHub::strokeRect(int x, int y, int w, int h, int t, std::uint32_t rgba) {
    fillRect(x, y, w, t, rgba);
    fillRect(x, y + h - t, w, t, rgba);
    fillRect(x, y, t, h, rgba);
    fillRect(x + w - t, y, t, h, rgba);
}

void PortalHub::drawText(int x, int y, int scale, std::string_view text, std::uint32_t rgba) {
    int penX = x;
    for (char ch : text) {
        if (ch == ' ') { penX += 4 * scale; continue; }
        const auto* rows = lookupGlyph(ch);
        if (rows) {
            for (int r = 0; r < 7; ++r) {
                for (int c = 0; c < 5; ++c) {
                    if (rows[r] & (1u << (4 - c))) {
                        fillRect(penX + c * scale, y + r * scale, scale, scale, rgba);
                    }
                }
            }
        }
        penX += 6 * scale;
    }
}

const std::vector<std::uint8_t>& PortalHub::renderCanvas() {
    if (!dirty_) return canvas_;
    rebuildLayout();

    const bool is2142 = (activeGame_ == RefractorGame::BF2142);
    const std::uint32_t bg = is2142 ? rgbaColor(10, 18, 28, 232) : rgbaColor(22, 18, 12, 232);
    const std::uint32_t panel = is2142 ? rgbaColor(16, 30, 46, 240) : rgbaColor(36, 28, 18, 240);
    const std::uint32_t accent = is2142 ? rgbaColor(52, 205, 255, 255) : rgbaColor(242, 168, 48, 255);
    const std::uint32_t border = is2142 ? rgbaColor(42, 118, 154, 255) : rgbaColor(135, 98, 46, 255);
    const std::uint32_t textCol = rgbaColor(240, 246, 252, 255);
    const std::uint32_t dimCol = rgbaColor(160, 178, 194, 255);

    fillRect(0, 0, kWidth, kHeight, bg);
    strokeRect(6, 6, kWidth - 12, kHeight - 12, 3, accent);

    // Header Bar + Title
    fillRect(20, 16, kWidth - 40, 82, panel);
    drawText(724, 42, 3, "REFRACTOR VR", accent);
    drawText(724, 70, 2, "QUEST STANDALONE PORTAL", dimCol);

    // Map List Frame
    fillRect(28, 112, 628, 558, panel);
    strokeRect(28, 112, 628, 558, 2, border);
    const auto& list = catalogs_[unsigned(activeGame_)];
    drawText(44, 122, 2, is2142 ? "BF2142 DEPLOYMENT MAPS (" + std::to_string(list.size()) + ")"
                                : "BF2 DEPLOYMENT MAPS (" + std::to_string(list.size()) + ")",
             accent);

    // Right Config Frame
    fillRect(668, 112, 584, 558, panel);
    strokeRect(668, 112, 584, 558, 2, border);
    if (!list.empty()) {
        const auto& sel = list[std::clamp(selectedMap_[unsigned(activeGame_)], 0, int(list.size()) - 1)];
        drawText(684, 130, 3, sel.displayName.substr(0, 24), textCol);
        drawText(684, 170, 2, is2142 ? "ENGINE: REFRACTOR 2 + MECHLEGS + TITAN" : "ENGINE: REFRACTOR 2 STANDALONE", dimCol);
        drawText(684, 200, 2, sel.supportsTitan ? "MODES: SINGLEPLAYER / CONQUEST / TITAN" : "MODES: SINGLEPLAYER / CONQUEST", accent);
    } else {
        drawText(684, 136, 3, "NO MAPS PREPARED", accent);
        drawText(684, 176, 2, "RUN REFRACTOR INSTALLER ON PC", dimCol);
    }

    // Buttons
    for (const auto& b : buttons_) {
        const bool hov = (b.id == hoveredButton_);
        std::uint32_t fill = b.primary ? accent
                           : b.active ? (is2142 ? rgbaColor(28, 92, 130, 255) : rgbaColor(115, 76, 24, 255))
                           : hov ? (is2142 ? rgbaColor(26, 60, 88, 255) : rgbaColor(78, 56, 30, 255))
                           : (is2142 ? rgbaColor(18, 38, 56, 255) : rgbaColor(48, 36, 22, 255));
        fillRect(b.rect.x, b.rect.y, b.rect.w, b.rect.h, fill);
        strokeRect(b.rect.x, b.rect.y, b.rect.w, b.rect.h, (b.active || hov || b.primary) ? 3 : 1,
                   (b.active || hov || b.primary) ? accent : border);
        const int scale = b.primary ? 3 : 2;
        const std::uint32_t fg = b.primary ? rgbaColor(10, 14, 18, 255) : textCol;
        const int textH = 7 * scale;
        drawText(b.rect.x + 18, b.rect.y + (b.rect.h - textH) / 2, scale, b.label, fg);
    }

    // Footer Status Strip
    drawText(36, 686, 2, "BF2 + BF2142 UNIFIED STANDALONE  |  POINT + TRIGGER TO SELECT", dimCol);

    dirty_ = false;
    ++serial_;
    return canvas_;
}

} // namespace refractor::portal
