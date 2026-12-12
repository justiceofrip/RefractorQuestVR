#pragma once
#include "portal_hub.h"
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <xr_linear.h>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace refractor::portal {

// GLES3 3D OpenXR Portal Hangar renderer:
// - Draws the tactical 3D floor grid & ambient bay backdrop
// - Draws optional BF2142 articulated L-5 Riesig & T-39 Bogatyr walkers (portal-walkers.bfls)
// - Draws the 1280x720 sRGB Portal Console panel + VR laser cursor
class PortalVisual {
public:
    void initialize(const std::filesystem::path& dataDir);
    void uploadCanvas(const std::vector<std::uint8_t>& rgba, int width, int height, std::uint64_t serial);
    void draw(const XrMatrix4x4f& vp, const PortalTheme& theme, float timeSeconds,
              const MenuPanel& panel, MenuHit cursor);
    void destroy();
    bool hasWalkers() const { return !walkers_.empty(); }

private:
    struct GpuMesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
        GLsizei indexCount = 0;
        float xOffset = 0.f, yawDeg = 0.f;
    };

    GLuint meshProgram_ = 0, panelProgram_ = 0;
    GLint meshMvpLoc_ = -1, meshModelLoc_ = -1, meshTintLoc_ = -1;
    GLint panelMvpLoc_ = -1, panelRectLoc_ = -1;
    GLuint gridVao_ = 0, gridVbo_ = 0;
    GLsizei gridVerts_ = 0;
    GLuint panelVao_ = 0, panelTex_ = 0;
    int texW_ = 0, texH_ = 0;
    std::uint64_t uploadedSerial_ = 0;
    std::vector<GpuMesh> walkers_;
};

} // namespace refractor::portal
