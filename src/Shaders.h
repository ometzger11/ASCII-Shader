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

inline const char* kTerrainVS = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform mat4 uViewProj;

out vec3 vPos;
out vec3 vNormal;

void main() {
    vPos = aPos;
    vNormal = aNormal;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

inline const char* kTerrainFS = "#version 330 core\n" ASCII_SHADER_LIGHTING R"(
in vec3 vPos;
in vec3 vNormal;

uniform float uHeightScale;
uniform float uWaterLevel;   // world height of water surface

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

    float wl = uWaterLevel / uHeightScale;
    vec3 col = sand;
    col = mix(col, grass,  smoothstep(wl + 0.02, wl + 0.06, h));
    col = mix(col, forest, smoothstep(0.05, 0.25, h));
    col = mix(col, rock,   smoothstep(0.35, 0.55, h));
    col = mix(col, snow,   smoothstep(0.60, 0.70, h) * (1.0 - smoothstep(0.35, 0.55, slope)));
    col = mix(col, rock,   smoothstep(0.25, 0.45, slope));   // steep = rock

    // Seabed: fade toward deep-water blue with depth (seen through the water plane).
    float depth = uWaterLevel - vPos.y;
    if (depth > 0.0) {
        col *= vec3(0.75, 0.85, 0.85);
        col = mix(col, vec3(0.06, 0.20, 0.38), smoothstep(0.0, 0.12 * uHeightScale, depth));
    }

    FragColor = vec4(shade(col, n, vPos), 1.0);
}
)";

inline const char* kWaterVS = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
out vec3 vPos;
void main() {
    vPos = aPos;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

inline const char* kWaterFS = "#version 330 core\n" ASCII_SHADER_LIGHTING R"(
in vec3 vPos;
uniform vec3  uWaterColor;
uniform float uWaterAlpha;
out vec4 FragColor;

void main() {
    vec3 n = vec3(0.0, 1.0, 0.0);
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
layout(location = 3) in float aTintWeight;
layout(location = 4) in vec4  iPosScale;   // xyz = position, w = scale
layout(location = 5) in vec2  iRotVar;     // x = yaw, y = brightness variation
layout(location = 6) in vec3  iTint;

uniform mat4  uViewProj;
uniform float uTime;
uniform float uSway;

out vec3 vPos;
out vec3 vNormal;
out vec3 vColor;

void main() {
    float c = cos(iRotVar.x), s = sin(iRotVar.x);
    mat3 rot = mat3(c, 0.0, -s,  0.0, 1.0, 0.0,  s, 0.0, c);

    vec3 world = iPosScale.xyz + rot * aPos * iPosScale.w;

    // Wind: displacement grows with height above the base.
    float k = aPos.y * aPos.y;
    vec2 wind = vec2(sin(uTime * 1.3 + iPosScale.x * 0.15 + iPosScale.z * 0.10),
                     0.5 * cos(uTime * 1.1 + iPosScale.x * 0.10 - iPosScale.z * 0.13));
    world.xz += wind * uSway * k * iPosScale.w;

    vPos = world;
    vNormal = rot * aNormal;
    vColor = mix(aColor * iRotVar.y, iTint, aTintWeight);
    gl_Position = uViewProj * vec4(world, 1.0);
}
)";

inline const char* kVegetationFS = "#version 330 core\n" ASCII_SHADER_LIGHTING R"(
in vec3 vPos;
in vec3 vNormal;
in vec3 vColor;

out vec4 FragColor;

void main() {
    FragColor = vec4(shade(vColor, vNormal, vPos), 1.0);
}
)";

#undef ASCII_SHADER_LIGHTING

} // namespace shaders
