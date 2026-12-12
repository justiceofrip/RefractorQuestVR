#include "portal_visual.h"
#include <cmath>
#include <stdexcept>

namespace refractor::portal {
namespace {
GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        throw std::runtime_error("Portal shader compile failed");
    }
    return s;
}
GLuint linkProgram(const char* vs, const char* fs) {
    GLuint v = compileShader(GL_VERTEX_SHADER, vs);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fs);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(p);
        throw std::runtime_error("Portal shader link failed");
    }
    return p;
}
} // namespace

void PortalVisual::initialize(const std::filesystem::path& dataDir) {
    const char* meshVs =
        "#version 300 es\n"
        "layout(location=0) in vec3 p;\n"
        "layout(location=1) in vec3 n;\n"
        "uniform mat4 mvp;\n"
        "uniform mat4 model;\n"
        "out vec3 normalW;\n"
        "void main(){ gl_Position = mvp * vec4(p, 1.0); normalW = mat3(model) * n; }";
    const char* meshFs =
        "#version 300 es\n"
        "precision highp float;\n"
        "in vec3 normalW;\n"
        "uniform vec3 tint;\n"
        "out vec4 color;\n"
        "void main(){\n"
        "  vec3 n = normalize(normalW);\n"
        "  float key = max(dot(n, normalize(vec3(0.4, 0.85, 0.35))), 0.0);\n"
        "  float rim = pow(1.0 - abs(n.z), 2.0) * 0.35;\n"
        "  color = vec4(tint * (0.28 + 0.72 * key) + tint * rim, 1.0);\n"
        "}";
    meshProgram_ = linkProgram(meshVs, meshFs);
    meshMvpLoc_ = glGetUniformLocation(meshProgram_, "mvp");
    meshModelLoc_ = glGetUniformLocation(meshProgram_, "model");
    meshTintLoc_ = glGetUniformLocation(meshProgram_, "tint");

    const char* panelVs =
        "#version 300 es\n"
        "uniform mat4 mvp;\n"
        "uniform vec4 rect;\n"
        "out vec2 uv;\n"
        "const vec2 q[6] = vec2[6](vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,0),vec2(1,1),vec2(0,1));\n"
        "void main(){ uv = q[gl_VertexID]; vec2 p = rect.xy + uv * rect.zw; gl_Position = mvp * vec4(p.x*2.0-1.0, 1.0-p.y*2.0, 0.0, 1.0); }";
    const char* panelFs =
        "#version 300 es\n"
        "precision highp float;\n"
        "in vec2 uv;\n"
        "uniform sampler2D tex;\n"
        "out vec4 color;\n"
        "void main(){ color = texture(tex, uv); }";
    panelProgram_ = linkProgram(panelVs, panelFs);
    panelMvpLoc_ = glGetUniformLocation(panelProgram_, "mvp");
    panelRectLoc_ = glGetUniformLocation(panelProgram_, "rect");
    glUseProgram(panelProgram_);
    glUniform1i(glGetUniformLocation(panelProgram_, "tex"), 0);
    glGenVertexArrays(1, &panelVao_);

    // Build tactical 3D floor grid (-16m..+16m, 1m spacing).
    std::vector<float> grid;
    for (int i = -16; i <= 16; ++i) {
        const float f = float(i);
        // Line along Z
        grid.insert(grid.end(), {f, 0.f, -16.f, 0.f, 1.f, 0.f, f, 0.f, 16.f, 0.f, 1.f, 0.f});
        // Line along X
        grid.insert(grid.end(), {-16.f, 0.f, f, 0.f, 1.f, 0.f, 16.f, 0.f, f, 0.f, 1.f, 0.f});
    }
    gridVerts_ = GLsizei(grid.size() / 6);
    glGenVertexArrays(1, &gridVao_);
    glBindVertexArray(gridVao_);
    glGenBuffers(1, &gridVbo_);
    glBindBuffer(GL_ARRAY_BUFFER, gridVbo_);
    glBufferData(GL_ARRAY_BUFFER, grid.size() * sizeof(float), grid.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glBindVertexArray(0);

    // Load optional BF2142 Walker Hangar pack (L-5 Riesig & T-39 Bogatyr exported from owner's install).
    auto pack = PortalWalkerPack::load(dataDir / "bf2142" / "portal-walkers.bfls");
    if (!pack) pack = PortalWalkerPack::load(dataDir / "portal-walkers.bfls");
    if (pack) {
        for (const auto& w : pack->walkers) {
            GpuMesh g;
            g.xOffset = w.xOffset;
            g.yawDeg = w.yawDeg;
            g.indexCount = GLsizei(w.indices.size());
            glGenVertexArrays(1, &g.vao);
            glBindVertexArray(g.vao);
            glGenBuffers(1, &g.vbo);
            glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
            glBufferData(GL_ARRAY_BUFFER, w.vertices.size() * sizeof(PortalVertex), w.vertices.data(), GL_STATIC_DRAW);
            glGenBuffers(1, &g.ibo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, w.indices.size() * sizeof(std::uint32_t), w.indices.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PortalVertex), nullptr);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(PortalVertex), reinterpret_cast<void*>(12));
            glBindVertexArray(0);
            walkers_.push_back(g);
        }
    }
}

void PortalVisual::uploadCanvas(const std::vector<std::uint8_t>& rgba, int width, int height, std::uint64_t serial) {
    if (serial == uploadedSerial_ || rgba.size() != size_t(width) * height * 4) return;
    bool alloc = !panelTex_ || texW_ != width || texH_ != height;
    if (!panelTex_) glGenTextures(1, &panelTex_);
    glBindTexture(GL_TEXTURE_2D, panelTex_);
    if (alloc) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        texW_ = width;
        texH_ = height;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    }
    uploadedSerial_ = serial;
}

void PortalVisual::draw(const XrMatrix4x4f& vp, const PortalTheme& theme, float timeSeconds,
                        const MenuPanel& panel, MenuHit cursor) {
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    // 1. Draw 3D Hangar Floor Grid
    glUseProgram(meshProgram_);
    XrMatrix4x4f identity;
    XrMatrix4x4f_CreateIdentity(&identity);
    glUniformMatrix4fv(meshMvpLoc_, 1, GL_FALSE, vp.m);
    glUniformMatrix4fv(meshModelLoc_, 1, GL_FALSE, identity.m);
    glUniform3f(meshTintLoc_, theme.gridAccent[0] * 0.45f, theme.gridAccent[1] * 0.45f, theme.gridAccent[2] * 0.45f);
    glBindVertexArray(gridVao_);
    glDrawArrays(GL_LINES, 0, gridVerts_);

    // 2. Draw BF2142 Riesig & Bogatyr Walkers flanking the hangar bay
    if (!walkers_.empty()) {
        const float tintScale = 0.45f + 0.55f * theme.walkerVisible;
        glUniform3f(meshTintLoc_, 0.55f * tintScale, 0.68f * tintScale, 0.78f * tintScale);
        for (const auto& w : walkers_) {
            const float yaw = w.yawDeg * 0.0174532925f + std::sin(timeSeconds * 0.25f) * 0.12f;
            XrVector3f pos{w.xOffset, 0.f, -8.5f};
            XrQuaternionf rot{0.f, std::sin(yaw * 0.5f), 0.f, std::cos(yaw * 0.5f)};
            XrVector3f one{1.f, 1.f, 1.f};
            XrMatrix4x4f model, mvp;
            XrMatrix4x4f_CreateTranslationRotationScale(&model, &pos, &rot, &one);
            XrMatrix4x4f_Multiply(&mvp, &vp, &model);
            glUniformMatrix4fv(meshMvpLoc_, 1, GL_FALSE, mvp.m);
            glUniformMatrix4fv(meshModelLoc_, 1, GL_FALSE, model.m);
            glBindVertexArray(w.vao);
            glDrawElements(GL_TRIANGLES, w.indexCount, GL_UNSIGNED_INT, nullptr);
        }
    }

    // 3. Draw 3D Portal Console Quad
    if (panelTex_ && panel.ready()) {
        XrVector3f pos{panel.center.x, panel.center.y, panel.center.z};
        XrVector3f scale{panel.width() * 0.5f, panel.width() * 0.5f / panel.aspect, 1.f};
        XrQuaternionf rot{0.f, std::sin(panel.yaw * 0.5f), 0.f, std::cos(panel.yaw * 0.5f)};
        XrMatrix4x4f model, mvp;
        XrMatrix4x4f_CreateTranslationRotationScale(&model, &pos, &rot, &scale);
        XrMatrix4x4f_Multiply(&mvp, &vp, &model);
        glUseProgram(panelProgram_);
        glUniformMatrix4fv(panelMvpLoc_, 1, GL_FALSE, mvp.m);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, panelTex_);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBindVertexArray(panelVao_);
        glUniform4f(panelRectLoc_, 0.f, 0.f, 1.f, 1.f);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        (void)cursor;
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
    }
    glBindVertexArray(0);
}

void PortalVisual::destroy() {
    for (auto& w : walkers_) {
        glDeleteVertexArrays(1, &w.vao);
        glDeleteBuffers(1, &w.vbo);
        glDeleteBuffers(1, &w.ibo);
    }
    walkers_.clear();
    if (gridVao_) glDeleteVertexArrays(1, &gridVao_);
    if (gridVbo_) glDeleteBuffers(1, &gridVbo_);
    if (panelVao_) glDeleteVertexArrays(1, &panelVao_);
    if (panelTex_) glDeleteTextures(1, &panelTex_);
    if (meshProgram_) glDeleteProgram(meshProgram_);
    if (panelProgram_) glDeleteProgram(panelProgram_);
    gridVao_ = gridVbo_ = panelVao_ = panelTex_ = meshProgram_ = panelProgram_ = 0;
    uploadedSerial_ = 0;
}

} // namespace refractor::portal
