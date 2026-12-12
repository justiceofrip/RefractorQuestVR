#pragma once
#include <algorithm>
#include <cmath>
#include "obf2/hud/render.h"

namespace obf2::hud {
// 'view' is the per-draw context. Its world positions may be projected without
// changing the simulation or the north-up deployment map.
inline std::vector<DrawPiece> buildCombatMinimap(const Node& node, const font::Font& font,
        const std::string& atlas, const Screen& screen, Context& view, const Context& fullMap, float heading,
        const std::vector<MapInfantry>& infantry) {
    const float uMid = (view.mapU0 + view.mapU1) * 0.5f;
    const float vMid = (view.mapV0 + view.mapV1) * 0.5f;
    const float uSpan = view.mapU1 - view.mapU0;
    const float vSpan = view.mapV1 - view.mapV0;
    const auto rect = nodeRect(node, screen, &view);
    if (uSpan <= 0 || vSpan <= 0 || view.mapWorldSize <= 0 || rect.width <= 0 || rect.height <= 0)
        return buildNode(node, font, atlas, screen, view);

    const float c = std::cos(heading), s = std::sin(heading);
    if (heading != 0) {
        for (auto& marker : view.mapMarkers) {
            const float x = (marker.worldX / view.mapWorldSize + 0.5f - uMid) / uSpan;
            const float y = (0.5f - marker.worldZ / view.mapWorldSize - vMid) / vSpan;
            marker.worldX = (uMid - 0.5f + (c*x + s*y)*uSpan) * view.mapWorldSize;
            marker.worldZ = (0.5f - vMid - (c*y - s*x)*vSpan) * view.mapWorldSize;
        }
    }
    auto pieces = buildNode(node, font, atlas, screen, view);
    const std::array<float,4> maskTransform{
        2*rect.x/screen.width - 1, 1 - 2*rect.y/screen.height,
        screen.width/(2*rect.width), -screen.height/(2*rect.height)
    };
    const float mapAlpha = view.variableAlpha("MenuMapAlpha").value_or(1.f);
    const float iconAlpha = view.variableAlpha("MenuMapIconAlpha").value_or(1.f);
    for (auto& piece : pieces) {
        piece.mapMaskTransform = maskTransform;
        piece.tint.a *= piece.texture == view.mapTexture ? mapAlpha : iconAlpha;
        if (heading == 0 || piece.texture != view.mapTexture) continue;
        // Sampling the background applies the inverse of the marker rotation.
        for (auto& vertex : piece.geometry.vertices) {
            const float x = (vertex.uv[0] - uMid) / uSpan;
            const float y = (vertex.uv[1] - vMid) / vSpan;
            vertex.uv[0] = uMid + (c*x - s*y)*uSpan;
            vertex.uv[1] = vMid + (s*x + c*y)*vSpan;
        }
    }
    // The hatch image covers the deployment map's original, uncut world square.
    // Clip that square to the area visible on the disc before rotating its corners.
    if (!view.combatAreaTexture.empty() && !pieces.empty() && pieces.front().texture == view.mapTexture) {
        const float left = std::max(view.mapU0, fullMap.mapU0);
        const float right = std::min(view.mapU1, fullMap.mapU1);
        const float top = std::max(view.mapV0, fullMap.mapV0);
        const float bottom = std::min(view.mapV1, fullMap.mapV1);
        if (right > left && bottom > top) {
            auto corner = [&](float u, float v) {
                const float x = (u-uMid)/uSpan, y = (v-vMid)/vSpan;
                const float px = rect.x + (.5f+c*x+s*y)*rect.width;
                const float py = rect.y + (.5f+c*y-s*x)*rect.height;
                return mesh::Vertex{{2*px/screen.width-1, 1-2*py/screen.height, 0}, {0,1,0},
                                    {(u-fullMap.mapU0)/(fullMap.mapU1-fullMap.mapU0),
                                     (v-fullMap.mapV0)/(fullMap.mapV1-fullMap.mapV0)}};
            };
            mesh::RenderMesh mesh;
            mesh.vertices = {corner(left,top),corner(right,top),corner(left,bottom),corner(right,bottom)};
            mesh.indices = {0,2,1,1,2,3};
            auto& range = mesh.ranges.emplace_back();
            range.maps.push_back(view.combatAreaTexture);
            range.indexCount = 6;
            auto tint = pieces.front().tint;
            tint.a *= .8f; // Native map draw's combat-area opacity.
            DrawPiece overlay{std::move(mesh),view.combatAreaTexture,&node,tint};
            overlay.mapMaskTransform = maskTransform;
            pieces.insert(pieces.begin()+1,std::move(overlay));
        }
    }
    if (pieces.empty() || pieces.front().texture != view.mapTexture) return pieces;
    const float scale = screen.height / 600.f;
    for (const auto& soldier : infantry) {
        const float x = (soldier.worldX/view.mapWorldSize + .5f - uMid)/uSpan;
        const float y = (.5f - soldier.worldZ/view.mapWorldSize - vMid)/vSpan;
        const float cx = rect.x + (.5f+c*x+s*y)*rect.width;
        const float cy = rect.y + (.5f+c*y-s*x)*rect.height;
        const float angle = soldier.heading - heading;
        const float ca = std::cos(angle), sa = std::sin(angle);
        auto sprite = [&](const char* texture, float width, float height, Color tint) {
            const float radius = .5f*scale*std::hypot(width,height);
            if (cx+radius < rect.x || cy+radius < rect.y ||
                cx-radius > rect.x+rect.width || cy-radius > rect.y+rect.height) return;
            auto corner = [&](float u,float v) {
                const float dx=(u-.5f)*width*scale, dy=(v-.5f)*height*scale;
                const float px=cx+ca*dx-sa*dy, py=cy+sa*dx+ca*dy;
                return mesh::Vertex{{2*px/screen.width-1,1-2*py/screen.height,0},{0,1,0},{u,v}};
            };
            mesh::RenderMesh mesh;
            mesh.vertices = {corner(0,0),corner(1,0),corner(0,1),corner(1,1)};
            mesh.indices = {0,2,1,1,2,3};
            auto& range = mesh.ranges.emplace_back();
            range.maps.push_back(texture);
            range.indexCount = 6;
            tint.a *= iconAlpha;
            pieces.push_back({std::move(mesh),texture,&node,tint});
            pieces.back().mapMaskTransform = maskTransform;
        };
        if (soldier.local)
            sprite("Ingame/Player/Icons/Minimap/mini_LocalArrow2.tga",50,70,Color{});
        // Exact fill measured on the opaque white soldier texels in native captures.
        sprite("Ingame/Player/Icons/Minimap/mini_Soldier.dds",16,16,{65/255.f,141/255.f,227/255.f,1});
    }
    return pieces;
}
}  // namespace obf2::hud
