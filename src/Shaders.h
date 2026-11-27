#pragma once

// GLSL sources embedded as strings so the executable has no runtime file paths.

namespace shaders {

// Shared lighting + fog, prepended to fragment shaders.
#define ASCII_SHADER_LIGHTING R"(
uniform vec3  uLightDir;     // direction TO the light
uniform vec3  uCameraPos;
uniform vec3  uSkyColor;
uniform float uFogDensity;

vec3 shade(vec3 albedo, vec3 n, vec3 worldPos) {
    float diffuse = max(dot(normalize(n), normalize(uLightDir)), 0.0);
    vec3 lit = albedo * (0.30 + 0.70 * diffuse);
    float dist = length(worldPos - uCameraPos);
    float fog = 1.0 - exp(-pow(dist * uFogDensity, 2.0));
    return mix(lit, uSkyColor, clamp(fog, 0.0, 1.0));
}
)"

// Water surface motion shared by the water and terrain shaders, so the shoreline
// effects (wet sand, foam) on the terrain line up with the moving water.
#define ASCII_SHADER_WAVES R"(
uniform float uTime;
uniform float uTide;   // meters, slow rise/fall
uniform float uWave;   // meters, rolling waves

float waterOffset(vec2 p) {
    float tide = uTide * sin(uTime * 0.12);                        // ~50 s cycle
    float w = sin(dot(p, vec2( 0.80,  0.60)) * 0.09 + uTime * 0.9) * 0.6
            + sin(dot(p, vec2(-0.50,  0.85)) * 0.15 + uTime * 1.4) * 0.3
            + sin(dot(p, vec2( 0.30, -0.95)) * 0.27 + uTime * 2.1) * 0.1;
    return tide + uWave * w;
}
)"

inline const char* kTerrainVS = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in float aIsland;

uniform mat4 uViewProj;

out vec3 vPos;
out vec3 vNormal;
out float vIsland;

void main() {
    vPos = aPos;
    vNormal = aNormal;
    vIsland = aIsland;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

inline const char* kTerrainFS = "#version 330 core\n" ASCII_SHADER_LIGHTING ASCII_SHADER_WAVES R"(
in vec3 vPos;
in vec3 vNormal;
in float vIsland;

uniform float uHeightScale;
uniform float uWaterLevel;   // world height of the still water surface

out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    float h = vPos.y / uHeightScale;          // roughly [-1, 1]
    float slope = 1.0 - n.y;                  // 0 flat, 1 vertical

    vec3 sand  = vec3(0.76, 0.70, 0.50);
    vec3 grass = vec3(0.30, 0.52, 0.22);
    vec3 forest= vec3(0.16, 0.36, 0.16);
    vec3 rock  = vec3(0.45, 0.42, 0.40);
    vec3 snow  = vec3(0.95, 0.96, 0.98);

    // Sand band: much wider on islands (keep in sync with kIslandSandTop in Vegetation.cpp).
    float wl = uWaterLevel / uHeightScale;
    float grassStart = mix(wl + 0.02, wl + 0.09, vIsland);
    float grassFull  = mix(wl + 0.06, wl + 0.14, vIsland);
    vec3 col = sand;
    col = mix(col, grass,  smoothstep(grassStart, grassFull, h));
    col = mix(col, forest, smoothstep(0.05, 0.25, h));
    col = mix(col, rock,   smoothstep(0.35, 0.55, h));
    col = mix(col, snow,   smoothstep(0.60, 0.70, h) * (1.0 - smoothstep(0.35, 0.55, slope)));
    col = mix(col, rock,   smoothstep(0.25, 0.45, slope));   // steep = rock

    // Shoreline, relative to the moving water surface at this spot.
    float surf  = uWaterLevel + waterOffset(vPos.xz);
    float above = vPos.y - surf;

    // Wet sand: a darker strip just above the waterline (water recently reached it).
    float wetH = 0.35 + uWave * 1.5;
    if (above > 0.0) col *= mix(0.72, 1.0, smoothstep(0.0, wetH, above));

    // Foam: broken white line right at the water's edge, drifting with time.
    float band = 1.0 - smoothstep(0.0, 0.12 + uWave * 0.4, abs(above));
    float pattern = 0.5 + 0.5 * sin(vPos.x * 1.7 + vPos.z * 1.3 + uTime * 2.0)
                              * sin(vPos.z * 2.3 - vPos.x * 0.7 - uTime * 1.5);
    col = mix(col, vec3(0.92, 0.95, 0.97), band * smoothstep(0.25, 0.75, pattern) * 0.85);

    // Seabed: fade toward deep-water blue with depth (seen through the water).
    float depth = surf - vPos.y;
    if (depth > 0.0) {
        col *= vec3(0.75, 0.85, 0.85);
        col = mix(col, vec3(0.06, 0.20, 0.38), smoothstep(0.0, 0.12 * uHeightScale, depth));
    }

    FragColor = vec4(shade(col, n, vPos), 1.0);
}
)";

inline const char* kWaterVS = "#version 330 core\n" ASCII_SHADER_WAVES R"(
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
out vec3 vPos;
out vec3 vNormal;
void main() {
    vec3 p = aPos;
    p.y += waterOffset(p.xz);
    // Normal from the wave slope (central differences) for moving glints.
    const float e = 0.5;
    float dx = waterOffset(p.xz + vec2(e, 0.0)) - waterOffset(p.xz - vec2(e, 0.0));
    float dz = waterOffset(p.xz + vec2(0.0, e)) - waterOffset(p.xz - vec2(0.0, e));
    vNormal = normalize(vec3(-dx, 2.0 * e, -dz));
    vPos = p;
    gl_Position = uViewProj * vec4(p, 1.0);
}
)";

inline const char* kWaterFS = "#version 330 core\n" ASCII_SHADER_LIGHTING R"(
in vec3 vPos;
in vec3 vNormal;
uniform vec3  uWaterColor;
uniform float uWaterAlpha;
out vec4 FragColor;

void main() {
    vec3 n = normalize(vNormal);
    vec3 v = normalize(uCameraPos - vPos);
    // Sun glint
    float spec = pow(max(dot(reflect(-normalize(uLightDir), n), v), 0.0), 80.0) * 0.6;
    // Looking straight down you see through more; at grazing angles water reflects the sky.
    float fresnel = pow(1.0 - max(v.y, 0.0), 3.0);
    vec3 col = mix(uWaterColor, uSkyColor, fresnel * 0.6);
    float alpha = mix(uWaterAlpha, 1.0, fresnel);
    FragColor = vec4(shade(col, n, vPos) + spec, alpha);
}
)";

inline const char* kVegetationVS = R"(#version 330 core
layout(location = 0) in vec3  aPos;
layout(location = 1) in vec3  aNormal;
layout(location = 2) in vec3  aColor;
layout(location = 3) in float aMode;       // 0 plain, 1 = instance tint, 2 = leaf (color * tint)
layout(location = 4) in vec4  iPosScale;   // xyz = position, w = scale
layout(location = 5) in vec4  iParams;     // x = yaw, y = brightness, z = width stretch, w = lean
layout(location = 6) in vec3  iTint;

uniform mat4  uViewProj;
uniform float uTime;
uniform float uSway;

out vec3 vPos;
out vec3 vNormal;
out vec3 vColor;
out vec3 vLocal;        // model-space position (bark patterns stick to the mesh)
flat out float vMode;

void main() {
    float c = cos(iParams.x), s = sin(iParams.x);
    mat3 rot = mat3(c, 0.0, -s,  0.0, 1.0, 0.0,  s, 0.0, c);

    vec3 local = aPos;
    local.xz *= iParams.z;          // wider / narrower
    local.x  += local.y * iParams.w; // lean (shear; rotated with the yaw)

    vec3 world = iPosScale.xyz + rot * local * iPosScale.w;

    // Wind: displacement grows with height above the base.
    float k = aPos.y * aPos.y;
    vec2 wind = vec2(sin(uTime * 1.3 + iPosScale.x * 0.15 + iPosScale.z * 0.10),
                     0.5 * cos(uTime * 1.1 + iPosScale.x * 0.10 - iPosScale.z * 0.13));
    world.xz += wind * uSway * k * iPosScale.w;

    vPos = world;
    vNormal = rot * aNormal;
    vec3 base = aColor * iParams.y;
    if (aMode > 0.5 && aMode < 1.5)      vColor = iTint;          // petals
    else if (aMode > 1.5 && aMode < 2.5) vColor = base * iTint;   // leaves
    else                                 vColor = base;           // plain, birch
    vLocal = aPos;
    vMode = aMode;
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";

inline const char* kVegetationFS = "#version 330 core\n" ASCII_SHADER_LIGHTING R"(
in vec3 vPos;
in vec3 vNormal;
in vec3 vColor;
in vec3 vLocal;
flat in float vMode;

out vec4 FragColor;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

// Birch bark: short dark horizontal dashes (lenticels) + darker base.
float birchMarks(vec3 p) {
    float ang = atan(p.z, p.x);                       // around the trunk
    vec2 g = vec2(ang * 2.5, p.y * 38.0);             // cells: wide around, thin vertically
    vec2 cell = floor(g), f = fract(g);
    float h = hash2(cell);
    float halfLen = 0.15 + 0.3 * hash2(cell + 17.0);  // dash length varies
    float dash = step(0.72, h)
               * step(abs(f.y - 0.5), 0.16)
               * step(abs(f.x - 0.5), halfLen);
    float base = (1.0 - smoothstep(0.0, 0.14, p.y)) * 0.7;
    return max(dash, base);
}

void main() {
    vec3 col = vColor;
    if (vMode > 2.5) col = mix(col, vec3(0.08, 0.07, 0.06), birchMarks(vLocal));
    FragColor = vec4(shade(col, vNormal, vPos), 1.0);
}
)";

#undef ASCII_SHADER_LIGHTING
#undef ASCII_SHADER_WAVES

} // namespace shaders
