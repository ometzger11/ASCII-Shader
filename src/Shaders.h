#pragma once

// GLSL sources embedded as strings so the executable has no runtime file paths.

namespace shaders {

// Shared lighting + fog, prepended to fragment shaders.
#define ASCII_SHADER_LIGHTING R"(
uniform vec3  uLightDir;     // direction TO the light
uniform vec3  uCameraPos;
uniform vec3  uSkyColor;
uniform float uFogDensity;

// Sun shadow map (rendered from the light each frame around the camera).
uniform sampler2DShadow uShadowMap;
uniform mat4  uLightViewProj;
uniform float uShadowOn;      // 0 = off
uniform float uShadowTexel;   // world meters per shadow-map texel

float shadowFactor(vec3 p, vec3 n) {
    if (uShadowOn < 0.5) return 1.0;
    // Normal offset (scaled to texel size) avoids shadow acne on lit surfaces.
    vec3 q = p + n * uShadowTexel * 1.5;
    vec4 lp = uLightViewProj * vec4(q, 1.0);
    vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
    if (c.x <= 0.0 || c.y <= 0.0 || c.x >= 1.0 || c.y >= 1.0 || c.z >= 1.0) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)                       // 3x3 PCF (x2x2 hardware)
        for (int x = -1; x <= 1; ++x)
            sum += texture(uShadowMap, vec3(c.xy + vec2(x, y) * texel, c.z - 0.0004));
    float s = sum / 9.0;
    // Fade out toward the edge of the shadow area so there's no hard cutoff.
    vec2 e = min(c.xy, 1.0 - c.xy);
    return mix(1.0, s, smoothstep(0.0, 0.08, min(e.x, e.y)));
}

vec3 shade(vec3 albedo, vec3 n, vec3 worldPos) {
    n = normalize(n);
    vec3 L = normalize(uLightDir);
    float diffuse = max(dot(n, L), 0.0) * shadowFactor(worldPos, n);
    // Hemisphere ambient: sky light from above, dim ground bounce from below,
    // so undersides read darker than tops.
    vec3 ambient = mix(vec3(0.13, 0.12, 0.11), vec3(0.32, 0.36, 0.42), n.y * 0.5 + 0.5);
    vec3 lit = albedo * (ambient + 0.78 * diffuse * vec3(1.0, 0.97, 0.90));
    float dist = length(worldPos - uCameraPos);
    float fog = 1.0 - exp(-pow(dist * uFogDensity, 2.0));
    return mix(lit, uSkyColor, clamp(fog, 0.0, 1.0));
}
)"

// Depth-only fragment shader for the shadow pass (paired with the normal VS).
inline const char* kDepthFS = R"(#version 330 core
void main() {}
)";

// Water surface motion shared by the water and terrain shaders, so the shoreline
// effects (wet sand, foam) on the terrain line up with the moving water.
#define ASCII_SHADER_WAVES R"(
uniform float uTime;
uniform float uTide;   // meters, slow rise/fall
uniform float uWave;   // meters, rolling waves (at the shore)
uniform float uSwell;  // wave height multiplier in deep water (1 = same as shore)
uniform float uChop;   // crest sharpening in open water (0 = smooth rolling waves)
uniform sampler2D uHeightTex;   // ground height (seabed included), one texel per grid vertex
uniform float uTerrainSize;     // world size of the terrain patch
uniform float uGridN;           // heightmap resolution

float tideOffset() { return uTide * sin(uTime * 0.12); }          // ~50 s cycle

float wnHash(float n) { return fract(sin(n * 12.9898) * 43758.5453); }
float wnHash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float wnNoise(vec2 p) {                       // smooth value noise in [0, 1]
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(wnHash2(i), wnHash2(i + vec2(1, 0)), f.x),
               mix(wnHash2(i + vec2(0, 1)), wnHash2(i + vec2(1, 1)), f.x), f.y);
}

// Wave field. Avoids visible repetition by:
//  - 12 waves with non-harmonic wavelengths, varied heights and scattered directions
//    around a wind direction, each moving at its own deep-water speed,
//  - two layers of rotated domain warping so crests wander (rotation hides the
//    value-noise grid),
//  - two layers of slow amplitude modulation (wave groups: calmer/rougher patches).
// Returns (horizontal x, height, horizontal z); height roughly [-1, 1]. The
// horizontal part is the Gerstner-style sideways motion that sharpens crests.
const mat2 kRotA = mat2(0.8, 0.6, -0.6, 0.8);
const mat2 kRotB = mat2(0.39, -0.92, 0.92, 0.39);

vec3 waveField(vec2 p) {
    vec2 w = vec2(wnNoise(kRotA * p * 0.006), wnNoise(kRotA * p * 0.006 + 17.0)) - 0.5;
    w += (vec2(wnNoise(kRotB * p * 0.017 + 5.0), wnNoise(kRotB * p * 0.017 + 29.0)) - 0.5) * 0.5;
    vec2 q = p + w * 36.0;

    const float wind = 0.65;                  // main wave direction (radians)
    vec3 sum = vec3(0.0);
    float norm = 0.0;
    for (int i = 0; i < 12; ++i) {
        float fi = float(i);
        float ang = wind + (wnHash(fi + 1.0) - 0.5) * 2.0;
        vec2  d = vec2(cos(ang), sin(ang));
        float lambda = 90.0 * pow(0.78, fi);  // 90 m .. ~6 m
        float k = 6.2831853 / lambda;
        float omega = sqrt(9.8 * k);          // deep-water dispersion
        float a = pow(0.82, fi) * (0.7 + 0.6 * wnHash(fi + 41.0));
        float th = dot(q, d) * k - omega * uTime * 0.6 + wnHash(fi + 7.0) * 6.2831853;
        sum += a * vec3(d.x * cos(th), sin(th), d.y * cos(th));
        norm += a;
    }
    float groups = 0.35 + 0.9 * (0.65 * wnNoise(kRotB * p * 0.0035 + vec2(uTime * 0.02, -uTime * 0.015))
                               + 0.35 * wnNoise(kRotA * p * 0.009 - uTime * 0.01));
    vec3 r = sum / norm * 1.6 * groups;       // random phases rarely all peak together
    r.y = clamp(r.y, -1.2, 1.2);
    return r;
}

float waveShape(vec2 p) { return waveField(p).y; }

// Water height offset near the shore (shoreline effects use this).
float waterOffset(vec2 p) { return tideOffset() + uWave * waveShape(p); }

float groundAt(vec2 p) {
    vec2 g = (p / uTerrainSize + 0.5) * (uGridN - 1.0);
    return texture(uHeightTex, (g + 0.5) / uGridN).r;
}
// 0 in the shallows .. 1 in open water (by still-water depth in meters).
float deepness(float depth) { return smoothstep(3.0, 20.0, depth); }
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
out float vCrest;   // wave pattern value here (-1 trough .. 1 crest)
out float vDeep;    // 0 shallows .. 1 open water

void main() {
    vec3 p = aPos;
    // Waves grow from shore height to uSwell x that height in open water, so the
    // shoreline motion is unchanged while the ocean visibly rolls.
    float deep = deepness(aPos.y - groundAt(aPos.xz));
    float amp  = uWave * mix(1.0, uSwell, deep);
    vec3  wf   = waveField(p.xz);
    float w    = wf.y;
    p.y += tideOffset() + amp * w;
    // Sideways motion toward crests (sharper peaks, flatter troughs) in open water.
    p.xz += vec2(wf.x, wf.z) * amp * uChop * deep;

    // Normal from the wave slope (central differences) for moving glints.
    const float e = 1.0;
    float dx = (waveShape(p.xz + vec2(e, 0.0)) - waveShape(p.xz - vec2(e, 0.0))) * amp;
    float dz = (waveShape(p.xz + vec2(0.0, e)) - waveShape(p.xz - vec2(0.0, e))) * amp;
    vNormal = normalize(vec3(-dx, 2.0 * e, -dz));
    vCrest = w;
    vDeep = deep;
    vPos = p;
    gl_Position = uViewProj * vec4(p, 1.0);
}
)";

inline const char* kWaterFS = "#version 330 core\n" ASCII_SHADER_LIGHTING ASCII_SHADER_WAVES R"(
in vec3 vPos;
in vec3 vNormal;
in float vCrest;
in float vDeep;
uniform vec3      uWaterColor;
uniform float     uWaterAlpha;
uniform float     uFoam;         // foam amount (0 = none, 1 = normal, 2 = lots)
out vec4 FragColor;

float hash2(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {                 // smooth value noise, breaks foam into wisps
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash2(i), hash2(i + vec2(1, 0)), f.x),
               mix(hash2(i + vec2(0, 1)), hash2(i + vec2(1, 1)), f.x), f.y);
}

void main() {
    vec3 n = normalize(vNormal);
    vec3 v = normalize(uCameraPos - vPos);

    // Fine ripples too small for the water grid: perturb the normal with the
    // analytic slope of a few short, fast waves (stronger in open water).
    vec2 q = vPos.xz;
    vec2 grad = vec2(0.0);
    for (int i = 0; i < 6; ++i) {             // scattered directions, non-harmonic sizes
        float fi = float(i);
        float ang = wnHash(fi + 20.0) * 6.2831853;
        vec2  d = vec2(cos(ang), sin(ang));
        float k = 6.2831853 / (7.0 * pow(0.7, fi));   // 7 m .. ~1.2 m
        float ph = dot(q, d) * k - sqrt(9.8 * k) * uTime * 0.6 + wnHash(fi + 31.0) * 6.2831853;
        grad += d * cos(ph) * 0.035;
    }
    grad *= 0.4 + 0.8 * wnNoise(q * 0.05 + uTime * 0.05);   // patchy, not uniform
    float rippleK = uWave * (0.6 + 1.6 * vDeep) * 2.0;
    n = normalize(vec3(n.x - grad.x * rippleK, n.y, n.z - grad.y * rippleK));

    // Water depth here: surface height minus the ground under it.
    vec2 g  = (vPos.xz / uTerrainSize + 0.5) * (uGridN - 1.0);   // grid coords
    vec2 uv = (g + 0.5) / uGridN;                                // texel centers
    float depth = vPos.y - texture(uHeightTex, uv).r;
    if (depth < -0.05) discard;                                  // under dry land: hidden anyway

    // Ground slope under the water (rise per meter), from neighbouring texels.
    float texel = 1.0 / uGridN;
    float cell  = uTerrainSize / (uGridN - 1.0);                 // meters between texels
    float hL = texture(uHeightTex, uv - vec2(texel, 0.0)).r, hR = texture(uHeightTex, uv + vec2(texel, 0.0)).r;
    float hD = texture(uHeightTex, uv - vec2(0.0, texel)).r, hU = texture(uHeightTex, uv + vec2(0.0, texel)).r;
    float groundSlope = length(vec2(hR - hL, hU - hD)) / (2.0 * cell);
    // 1 on gently sloping beaches, 0 against steep banks and cliffs.
    // sqrt keeps both ends (beach = 1, cliff = 0) but is generous to medium slopes.
    float gentle = sqrt(1.0 - smoothstep(0.12, 0.55, groundSlope));

    // Shallow water is lighter/greener and clearer; deep water is the base color.
    float shallow = 1.0 - smoothstep(0.0, 4.0, depth);
    vec3  col     = mix(uWaterColor, vec3(0.20, 0.55, 0.60), shallow * 0.7);

    // Open water: lighter crests, darker troughs so the swell reads at a distance.
    float c = vCrest * vDeep;
    col *= 1.0 + 0.22 * c;
    col += vec3(0.03, 0.05, 0.05) * max(c, 0.0);

    // Sun glint
    float spec = pow(max(dot(reflect(-normalize(uLightDir), n), v), 0.0), 80.0) * 0.6;
    // Looking straight down you see through more; at grazing angles water reflects the sky.
    float fresnel = pow(1.0 - max(v.y, 0.0), 3.0);
    col = mix(col, uSkyColor, fresnel * 0.6);
    float alpha = mix(uWaterAlpha * (1.0 - 0.5 * shallow), 1.0, fresnel);

    // ---- Foam (on the water); uFoam scales how much there is (0 none .. 2 lots) ----
    float fa = uFoam;
    float wisps = vnoise(vPos.xz * 0.6 + vec2(uTime * 0.15, -uTime * 0.1))
                * 0.6 + vnoise(vPos.xz * 1.7 - uTime * 0.3) * 0.4;
    // Edge foam where the water thins out against the shore. Gentle beaches get a
    // deeper (so much wider) band; steep banks only a thin one.
    float edgeDepth = (0.25 + uWave * 1.2) * (0.4 + 0.6 * fa) * mix(0.35, 1.4, gentle);
    float edge = (1.0 - smoothstep(0.0, edgeDepth, depth)) * mix(0.4, 1.0, gentle);
    // Surf lines: crests of constant phase move toward shallower water over time.
    // Waves only break over shallow, gently sloping ground; none against cliffs.
    float crest = sin(depth * 5.0 + uTime * 2.2 + vnoise(vPos.xz * 0.25) * 4.0);
    float surf  = smoothstep(0.88 - 0.13 * fa, 1.0, crest) * (1.0 - smoothstep(0.4, 0.8 + fa, depth))
                * smoothstep(0.05, 0.6, gentle);
    // More foam = more of the wisp pattern passes the threshold (extra on beaches).
    float lo = 0.50 - 0.25 * fa - 0.08 * gentle, hi = 0.80 - 0.20 * fa - 0.05 * gentle;
    float foam = clamp(edge * smoothstep(lo, hi, wisps) + surf * smoothstep(lo + 0.1, hi + 0.1, wisps), 0.0, 1.0);
    foam *= min(1.0, 0.5 + 0.4 * fa) * step(0.001, fa);   // opacity

    // Whitecaps: scattered breaking crests out in open water.
    float capNoise = vnoise(vPos.xz * 0.3 + vec2(uTime * 0.25, uTime * 0.1));
    float caps = smoothstep(0.42, 0.8, vCrest) * vDeep * smoothstep(0.45, 0.8, capNoise)
               * smoothstep(0.3, 0.7, wisps) * min(1.0, fa * 0.8);
    foam = max(foam, caps * 0.9);

    col   = mix(col, vec3(0.94, 0.97, 0.99), foam);
    alpha = mix(alpha, 1.0, foam);
    FragColor = vec4(shade(col, n, vPos) + spec * (1.0 - foam), alpha);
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
layout(location = 7) in vec2  iTilt;       // x = pitch (about local z), y = roll (about local x)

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

    // Ground-following tilt (crabs, shells): pitch about local z, then roll about local x.
    float cp = cos(iTilt.x), sp = sin(iTilt.x), cr = cos(iTilt.y), sr = sin(iTilt.y);
    mat3 tilt = mat3(1.0, 0.0, 0.0,  0.0, cr, -sr,  0.0, sr, cr)      // roll  (columns)
              * mat3(cp, sp, 0.0,  -sp, cp, 0.0,  0.0, 0.0, 1.0);     // pitch (columns)
    local = tilt * local;

    vec3 world = iPosScale.xyz + rot * local * iPosScale.w;

    // Wind: displacement grows with height above the base.
    float k = aPos.y * aPos.y;
    vec2 wind = vec2(sin(uTime * 1.3 + iPosScale.x * 0.15 + iPosScale.z * 0.10),
                     0.5 * cos(uTime * 1.1 + iPosScale.x * 0.10 - iPosScale.z * 0.13));
    world.xz += wind * uSway * k * iPosScale.w;

    vPos = world;
    vNormal = rot * (tilt * aNormal);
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

uniform float uAoHeight;   // >0: darken toward the base of the model (model-space height)

void main() {
    vec3 col = vColor;
    if (vMode > 2.5) col = mix(col, vec3(0.08, 0.07, 0.06), birchMarks(vLocal));
    // Cheap ambient occlusion: dense foliage/rock is darker low down and inside.
    if (uAoHeight > 0.0) col *= mix(0.55, 1.0, smoothstep(-0.05, uAoHeight, vLocal.y));
    FragColor = vec4(shade(col, vNormal, vPos), 1.0);
}
)";

// Sky: fullscreen triangle behind everything. Gradient from horizon to zenith,
// plus the sun (cartoon disc with rays, or a realistic bright disc + glow).
inline const char* kSkyVS = R"(#version 330 core
out vec2 vNdc;
void main() {
    // Fullscreen triangle from gl_VertexID (no vertex buffer needed).
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vNdc = p;
    gl_Position = vec4(p, 1.0, 1.0);
}
)";

inline const char* kSkyFS = R"(#version 330 core
in vec2 vNdc;
uniform mat4  uInvViewProj;
uniform vec3  uCameraPos;
uniform vec3  uSunDir;       // direction TO the sun
uniform vec3  uHorizon;      // also the fog color, so distant terrain blends in
uniform vec3  uZenith;
uniform float uSunSize;      // angular radius of the disc (radians)
uniform int   uSunStyle;     // 0 = cartoon, 1 = realistic
uniform float uTime;
out vec4 FragColor;

void main() {
    vec4 far = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(far.xyz / far.w - uCameraPos);

    // Gradient: zenith overhead, horizon at eye level (slightly darker below).
    float up = clamp(dir.y, -1.0, 1.0);
    vec3 col = mix(uHorizon, uZenith, pow(max(up, 0.0), 0.6));
    if (up < 0.0) col = mix(uHorizon, uHorizon * 0.85, min(-up * 4.0, 1.0));

    vec3 s = normalize(uSunDir);
    float a = acos(clamp(dot(dir, s), -1.0, 1.0));   // angle from sun center
    float aa = fwidth(a) * 1.5;                      // antialiasing width

    // Soft glow around the sun (both styles).
    col += vec3(1.0, 0.85, 0.55) * exp(-a * 7.0) * 0.25;

    if (uSunStyle == 0) {
        // Cartoon: flat disc + pointed rays, slowly turning.
        vec3 u = normalize(cross(s, abs(s.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0)));
        vec3 v = cross(u, s);
        float theta = atan(dot(dir, v), dot(dir, u));
        const float N = 12.0;
        float tw = abs(fract(theta * N / 6.2831853 + uTime * 0.01) * 2.0 - 1.0);  // 0 at ray center
        float R = uSunSize;
        float rayOuter = R * (1.3 + 0.9 * max(0.0, 1.0 - tw * 2.2));
        float ray  = smoothstep(R * 1.18 - aa, R * 1.18 + aa, a)
                   * (1.0 - smoothstep(rayOuter - aa, rayOuter + aa, a))
                   * step(tw, 0.45);
        float disc = 1.0 - smoothstep(R - aa, R + aa, a);
        col = mix(col, vec3(1.0, 0.72, 0.22), ray);
        col = mix(col, vec3(1.0, 0.88, 0.35), disc);
    } else {
        // Realistic: small, very bright disc with a hot core and wide bloom.
        float R = uSunSize * 0.45;
        float disc = 1.0 - smoothstep(R - aa, R + aa, a);
        col += vec3(1.0, 0.9, 0.7) * exp(-a * 25.0) * 0.6;
        col = mix(col, vec3(1.0, 0.98, 0.9), disc);
    }
    FragColor = vec4(col, 1.0);
}
)";

#undef ASCII_SHADER_LIGHTING
#undef ASCII_SHADER_WAVES

} // namespace shaders
