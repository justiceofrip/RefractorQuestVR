#pragma once

// std140 packs four scalar page widths into each vector. The largest supported
// map grid uses the GLES 3.0 minimum 16 KiB uniform block. Both road and grass
// programs use binding point 0 (the default uniform-block binding).
#define BF2_GROUND_LIGHT_GLSL \
 "layout(std140) uniform GroundPageSizes { highp ivec4 pageWidths[1024]; };\n" \
 "vec3 sampleGroundMap(highp sampler2DArray pages, vec2 uv, int page){\n" \
 " float width=float(pageWidths[page/4][page%4]);\n" \
 " vec2 texel=clamp(uv*width,vec2(0.5),vec2(width-0.5));\n" \
 " return texture(pages,vec3(texel/float(textureSize(pages,0).x),float(page))).rgb;\n" \
 "}\n"
