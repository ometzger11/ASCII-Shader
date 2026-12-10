#include "Vegetation.h"
#include "Noise.h"
#include "Shader.h"
#include "Terrain.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>

namespace {

using Vertex   = Vegetation::Vertex;
using Instance = Vegetation::Instance;
using Verts    = std::vector<Vertex>;

constexpr float kPi    = 3.14159265f;
constexpr float kPlain = Vegetation::kModePlain;
constexpr float kTint  = Vegetation::kModeTint;
constexpr float kLeaf  = Vegetation::kModeLeaf;
constexpr float kBirch = Vegetation::kModeBirch;
constexpr float kSpots = Vegetation::kModeSpots;

// Top of the sand band, as a fraction of heightScale above the water (keep in sync
// with the terrain shader). Islands get a much wider beach.
constexpr float kSandTop       = 0.05f;
constexpr float kIslandSandTop = 0.10f;

// Crab leg-tip footprint (meters at scale 1): legs reach ~0.27 to each side.
constexpr float kCrabHalfLen = 0.12f;
constexpr float kCrabHalfWid = 0.25f;

// Number of procedural mesh variants per kind.
constexpr int kVariants[Vegetation::KindCount] = {
    /*Pine*/ 6, /*Broadleaf*/ 6, /*Bush*/ 4, /*Flower*/ 1, /*Grass*/ 1, /*Rock*/ 5,
    /*Palm*/ 4, /*Shell*/ 2, /*Crab*/ 1, /*Deer*/ 7};

// Deer parts (mesh variants of the Deer kind), posed every frame by the herd code.
enum DeerPart { kDeerBody, kDeerFawnBody, kDeerFrontLeg, kDeerHindLeg, kDeerNeck,
                kDeerHeadDoe, kDeerHeadBuck, kDeerPartCount };
// Attachment points in body space (meters at scale 1; deer faces local +x).
constexpr float kDeerHipX = 0.34f, kDeerHipY = 0.83f, kDeerHipZ = 0.10f;   // legs: +-x, +-z
const glm::vec3 kDeerNeckBase(0.44f, 0.95f, 0.0f);
const glm::vec3 kDeerNeckTop(0.20f, 0.55f, 0.0f);   // head joint, relative to the neck base

// ---------------------------------------------------------------- helpers

// Platform-independent uniform floats (std::uniform_real_distribution is not).
struct Rng {
    std::mt19937 m;
    explicit Rng(uint32_t seed) : m(seed) {}
    float next() { return static_cast<float>(m() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * next(); }
    int   below(int n) { return static_cast<int>(m() % static_cast<uint32_t>(n)); }
};

// Fit an object's footprint to the ground: sample the terrain at the front/back
// (local +-x, half-length hx) and right/left (local +-z, half-width hz) contact
// points. Returns pitch (nose up), roll (+z side up) and the mean contact height.
struct GroundFit { float pitch, roll, y; };
GroundFit fitGround(const Terrain& t, float x, float z, float yaw, float hx, float hz) {
    // Matches the vegetation shader's yaw: local +x -> (cos, -sin), local +z -> (sin, cos).
    glm::vec2 fwd(std::cos(yaw), -std::sin(yaw)), side(std::sin(yaw), std::cos(yaw));
    auto H = [&](glm::vec2 o) { return t.heightAt(x + o.x, z + o.y); };
    float hF = H(fwd * hx), hB = H(-fwd * hx), hR = H(side * hz), hL = H(-side * hz);
    return {std::atan2(hF - hB, 2.0f * hx), std::atan2(hR - hL, 2.0f * hz), 0.25f * (hF + hB + hR + hL)};
}

float smoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Flat-shaded triangle; normal flipped to point away from `center`.
void tri(Verts& v, glm::vec3 a, glm::vec3 b, glm::vec3 c,
         glm::vec3 color, glm::vec3 center, float mode = kPlain) {
    glm::vec3 n = glm::normalize(glm::cross(b - a, c - a));
    if (glm::dot(n, (a + b + c) / 3.0f - center) < 0.0f) n = -n;
    v.push_back({a, n, color, mode});
    v.push_back({b, n, color, mode});
    v.push_back({c, n, color, mode});
}

// Tapered cylinder from point a to point b (any direction), with a cap at b.
void limb(Verts& v, glm::vec3 a, glm::vec3 b, float ra, float rb, int seg,
          glm::vec3 color, float mode = kPlain) {
    glm::vec3 axis = glm::normalize(b - a);
    glm::vec3 helper = std::abs(axis.y) < 0.99f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
    glm::vec3 u = glm::normalize(glm::cross(axis, helper));
    glm::vec3 w = glm::cross(axis, u);
    glm::vec3 center = (a + b) * 0.5f;
    for (int i = 0; i < seg; ++i) {
        float a0 = 2.0f * kPi * i / seg, a1 = 2.0f * kPi * (i + 1) / seg;
        glm::vec3 d0 = std::cos(a0) * u + std::sin(a0) * w;
        glm::vec3 d1 = std::cos(a1) * u + std::sin(a1) * w;
        glm::vec3 p0 = a + d0 * ra, p1 = a + d1 * ra;
        glm::vec3 q0 = b + d0 * rb, q1 = b + d1 * rb;
        tri(v, p0, p1, q1, color, center, mode);
        tri(v, p0, q1, q0, color, center, mode);
        if (rb > 0.0f) tri(v, q0, q1, b, color, a, mode);
    }
}

// Continuous tube through a polyline. Consecutive segments share one ring of
// vertices at each joint (mitered: oriented along the averaged direction and
// widened so thickness stays constant), so bends have no gaps. Capped at the end.
void tube(Verts& v, const std::vector<glm::vec3>& pts, const std::vector<float>& radii,
          int seg, glm::vec3 color, float mode = kPlain,
          const std::vector<glm::vec3>* segColors = nullptr) {
    const size_t n = pts.size();
    if (n < 2 || radii.size() != n) return;

    std::vector<glm::vec3> dirs(n - 1);
    for (size_t i = 0; i + 1 < n; ++i) dirs[i] = glm::normalize(pts[i + 1] - pts[i]);

    // Build one ring per point.
    std::vector<std::vector<glm::vec3>> rings(n, std::vector<glm::vec3>(seg));
    for (size_t i = 0; i < n; ++i) {
        glm::vec3 axis = i == 0 ? dirs[0] : i == n - 1 ? dirs[n - 2]
                                                       : glm::normalize(dirs[i - 1] + dirs[i]);
        float miter = 1.0f;
        if (i > 0 && i < n - 1) miter = 1.0f / std::max(0.5f, glm::dot(axis, dirs[i]));

        // Frame from a fixed reference so rings don't twist relative to each other.
        glm::vec3 ref = std::abs(axis.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
        glm::vec3 u = glm::normalize(ref - axis * glm::dot(ref, axis));
        glm::vec3 w = glm::cross(axis, u);
        for (int s = 0; s < seg; ++s) {
            float a = 2.0f * kPi * s / seg;
            rings[i][s] = pts[i] + (std::cos(a) * u + std::sin(a) * w) * radii[i] * miter;
        }
    }

    for (size_t i = 0; i + 1 < n; ++i) {
        glm::vec3 center = (pts[i] + pts[i + 1]) * 0.5f;
        glm::vec3 c = (segColors && i < segColors->size()) ? (*segColors)[i] : color;
        for (int s = 0; s < seg; ++s) {
            int s1 = (s + 1) % seg;
            tri(v, rings[i][s], rings[i][s1], rings[i + 1][s1], c, center, mode);
            tri(v, rings[i][s], rings[i + 1][s1], rings[i + 1][s], c, center, mode);
        }
    }
    for (int s = 0; s < seg; ++s)
        tri(v, rings[n - 1][s], rings[n - 1][(s + 1) % seg], pts[n - 1], color, pts[n - 2], mode);
}

// Deterministic per-position hash in [0,1) for vertex jitter.
float hash3(glm::vec3 p) {
    float s = std::sin(glm::dot(p, glm::vec3(12.9898f, 78.233f, 37.719f))) * 43758.5453f;
    return s - std::floor(s);
}

// Lumpy ellipsoid from a once-subdivided icosahedron. `salt` changes the lumps.
void blob(Verts& v, glm::vec3 center, glm::vec3 radii, float jitter,
          glm::vec3 color, float mode = kPlain, float salt = 0.0f) {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    const glm::vec3 base[12] = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    static const int faces[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};

    auto place = [&](glm::vec3 unit) {
        unit = glm::normalize(unit);
        float r = 1.0f + jitter * (hash3(unit + glm::vec3(salt)) * 2.0f - 1.0f);
        return center + unit * r * radii;
    };
    for (const auto& f : faces) {
        glm::vec3 a = base[f[0]], b = base[f[1]], c = base[f[2]];
        glm::vec3 ab = glm::normalize(a + b), bc = glm::normalize(b + c), ca = glm::normalize(c + a);
        glm::vec3 pa = place(a), pb = place(b), pc = place(c);
        glm::vec3 pab = place(ab), pbc = place(bc), pca = place(ca);
        tri(v, pa, pab, pca, color, center, mode);
        tri(v, pb, pbc, pab, color, center, mode);
        tri(v, pc, pca, pbc, color, center, mode);
        tri(v, pab, pbc, pca, color, center, mode);
    }
}

// ---------------------------------------------------------------- mesh variants
// Trees are ~1 unit tall; instances scale them. Each builder uses its own Rng
// so the same seed always produces the same shapes.

const glm::vec3 kBark(0.33f, 0.23f, 0.15f);
const glm::vec3 kBirchBark(0.82f, 0.80f, 0.74f);

// One pine tier: a cone whose base edge is a star (tips + notches). Tips hang at
// baseY, notches sit `droop` higher, so the edge reads as drooping branch ends.
// The underside is a shallow, darker inverted cone.
void pineTier(Verts& v, float baseY, float height, float rOuter, int tips, float rot,
              float droop, glm::vec3 color, glm::vec3 underColor) {
    const int n = tips * 2;
    std::vector<glm::vec3> ring(n);
    for (int k = 0; k < n; ++k) {
        float a = rot + kPi * k / tips;
        bool tip = (k % 2) == 0;
        float rad = tip ? rOuter : rOuter * 0.68f;
        ring[k] = {std::cos(a) * rad, baseY + (tip ? 0.0f : droop), std::sin(a) * rad};
    }
    glm::vec3 apex(0, baseY + height, 0);
    glm::vec3 hub(0, baseY + droop * 1.6f, 0);
    glm::vec3 inside(0, baseY + height * 0.3f, 0);
    for (int k = 0; k < n; ++k) {
        const glm::vec3& a = ring[k];
        const glm::vec3& b = ring[(k + 1) % n];
        tri(v, a, b, apex, color, inside, kLeaf);
        tri(v, b, a, hub, underColor, apex, kLeaf);   // underside faces down/out
    }
}

Verts makePine(Rng& r) {
    Verts v;
    const glm::vec3 needleChoices[] = {{0.10f, 0.27f, 0.15f}, {0.09f, 0.24f, 0.18f}, {0.12f, 0.29f, 0.13f}};
    const glm::vec3 needles = needleChoices[r.below(3)];

    // Few, tightly-ranged parameters: every variant keeps the classic tall,
    // narrow, perfectly upright pine silhouette.
    const int   tiers  = 4 + r.below(3);               // 4..6
    const float width  = r.range(0.27f, 0.34f);        // base tier radius (height is 1)
    const float trunkH = r.range(0.12f, 0.20f);        // visible trunk below the lowest tier
    const int   tips   = r.next() < 0.5f ? 6 : 7;

    // Straight trunk into the canopy; starts below ground for slopes.
    limb(v, {0, -0.08f, 0}, {0, 0.7f, 0}, 0.055f, 0.025f, 6, kBark);

    // Tiers evenly spaced, each overlapping the next; radius tapers linearly.
    const float canopy  = 1.0f - trunkH;
    const float spacing = canopy / (tiers + 0.8f);
    const float rotStep = kPi / tips;                  // half a tip: points don't line up
    for (int i = 0; i < tiers; ++i) {
        float t     = tiers > 1 ? static_cast<float>(i) / (tiers - 1) : 0.0f; // 0 bottom .. 1 top
        float baseY = trunkH + spacing * i;
        bool  top   = i == tiers - 1;
        float h     = top ? 1.0f - baseY : spacing * 2.3f;
        float rad   = width * (1.0f - 0.68f * t);
        float droop = rad * 0.22f;
        glm::vec3 col = needles * (0.82f + 0.30f * t);  // darker low, lighter high
        pineTier(v, baseY, h, rad, tips, rotStep * i, droop, col, needles * 0.55f);
    }
    return v;
}

// `birch` is decided by the caller (a fixed share of the variants) so every seed has some.
Verts makeBroadleaf(Rng& r, bool birch) {
    Verts v;
    r.next();   // keeps the other variants' shapes as they were
    const glm::vec3 bark = birch ? kBirchBark : kBark;
    const float barkMode = birch ? kBirch : kPlain;
    const glm::vec3 leaves = birch ? glm::vec3(0.32f, 0.50f, 0.18f) : glm::vec3(0.22f, 0.42f, 0.16f);
    const float sizeK  = birch ? 0.8f : 1.0f;                      // birches: smaller clumps
    const float spread = birch ? r.range(0.65f, 0.85f) : r.range(0.8f, 1.25f); // narrow .. spreading
    auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };

    // Trunk runs most of the way up (a central leader), slightly crooked, one continuous tube.
    const float trunkTop = r.range(0.72f, 0.86f);
    std::vector<glm::vec3> trunk = {{0, -0.08f, 0}};
    for (int i = 1; i <= 4; ++i) {
        float t = i / 4.0f;
        float wob = 0.05f * t;
        trunk.push_back({r.range(-wob, wob), trunkTop * t, r.range(-wob, wob)});
    }
    const float r0 = birch ? 0.05f : 0.07f;
    tube(v, trunk, {r0 * 1.05f, r0 * 0.85f, r0 * 0.68f, r0 * 0.5f, r0 * 0.35f}, 7, bark, barkMode);

    // Point on the trunk at height y (linear along the polyline).
    auto trunkAt = [&](float y) {
        for (size_t i = 0; i + 1 < trunk.size(); ++i)
            if (y <= trunk[i + 1].y) {
                float t = (y - trunk[i].y) / (trunk[i + 1].y - trunk[i].y);
                return trunk[i] + (trunk[i + 1] - trunk[i]) * t;
            }
        return trunk.back();
    };
    auto leafBlob = [&](glm::vec3 c, float rad, float flat) {
        blob(v, c, glm::vec3(rad, rad * flat, rad), 0.18f,
             leaves * r.range(0.85f, 1.12f), kLeaf, r.range(0.0f, 100.0f));
    };

    const float phase = r.range(0.0f, 2.0f * kPi);

    // Main scaffold limbs: 2-3 thick limbs forking off high on the trunk, angled up
    // and out, each holding a big leaf mass. Together they form the bulk of the crown.
    const int scaffolds = 2 + r.below(2);                 // 2..3
    for (int i = 0; i < scaffolds; ++i) {
        float ang  = phase + 2.0f * kPi * i / scaffolds + r.range(-0.35f, 0.35f);
        float tilt = r.range(0.45f, 0.75f) - (birch ? 0.15f : 0.0f);
        float len  = r.range(0.28f, 0.38f) * spread * sizeK;
        float y    = trunkTop * r.range(0.68f, 0.85f);
        float rb   = r0 * 0.6f;

        glm::vec3 dir(std::sin(tilt) * std::cos(ang), std::cos(tilt), std::sin(tilt) * std::sin(ang));
        glm::vec3 p0 = trunkAt(y);
        glm::vec3 p1 = p0 + dir * len * 0.5f;
        glm::vec3 p2 = p1 + glm::normalize(dir + glm::vec3(0, 0.9f, 0)) * len * 0.5f;
        tube(v, {p0, p1, p2}, {rb, rb * 0.72f, rb * 0.45f}, 6, bark, barkMode);

        float big = r.range(0.22f, 0.28f) * sizeK;
        leafBlob(p2 + glm::vec3(0, big * 0.35f, 0), big, r.range(0.7f, 0.85f));
        // Secondary mass hanging off the outer side of the limb fills out the crown.
        glm::vec3 outward = glm::normalize(glm::vec3(dir.x, 0.0f, dir.z));
        leafBlob(p1 + outward * big * 0.6f + glm::vec3(0, big * 0.3f, 0),
                 big * r.range(0.65f, 0.8f), 0.7f);
    }

    // Smaller side branches spiral up the middle of the trunk (golden angle). Low ones
    // are longer and flatter, high ones short and steep; each curves up at the tip.
    const int branches = 3 + r.below(3);                  // 3..5
    for (int i = 0; i < branches; ++i) {
        float t    = branches > 1 ? static_cast<float>(i) / (branches - 1) : 0.0f; // 0 low .. 1 high
        float y    = trunkTop * (lerp(0.42f, 0.80f, t) + r.range(-0.04f, 0.04f));
        float ang  = phase + 1.2f + i * 2.4f + r.range(-0.3f, 0.3f);
        float tilt = lerp(1.15f, 0.65f, t) + r.range(-0.12f, 0.12f) - (birch ? 0.25f : 0.0f);
        float len  = lerp(0.30f, 0.16f, t) * spread * sizeK * r.range(0.85f, 1.15f);
        float rb   = r0 * lerp(0.42f, 0.30f, t);

        glm::vec3 dir(std::sin(tilt) * std::cos(ang), std::cos(tilt), std::sin(tilt) * std::sin(ang));
        glm::vec3 p0 = trunkAt(y);
        glm::vec3 p1 = p0 + dir * len * 0.55f;
        glm::vec3 p2 = p1 + glm::normalize(dir + glm::vec3(0, 0.7f, 0)) * len * 0.45f;
        tube(v, {p0, p1, p2}, {rb, rb * 0.7f, rb * 0.35f}, 5, bark, barkMode);

        // Flattened clump at the tip (flatter on low branches = layered look).
        float lr = lerp(0.14f, 0.12f, t) * sizeK * r.range(0.85f, 1.15f);
        leafBlob(p2 + glm::vec3(0, lr * 0.3f, 0), lr, lerp(0.55f, 0.8f, t));

        // The lowest branches occasionally carry a little extra foliage.
        if (t < 0.5f && r.next() < 0.35f)
            leafBlob(p1 + glm::vec3(0, lr * 0.35f, 0), lr * 0.65f, 0.6f);

        // Occasional twig off the elbow with its own small clump.
        if (r.next() < 0.4f) {
            float a2 = ang + (r.next() < 0.5f ? -1.0f : 1.0f) * r.range(0.6f, 1.0f);
            glm::vec3 d2(std::sin(tilt) * std::cos(a2), std::cos(tilt) + 0.3f, std::sin(tilt) * std::sin(a2));
            glm::vec3 e2 = p1 + glm::normalize(d2) * len * r.range(0.35f, 0.55f);
            limb(v, p1, e2, rb * 0.45f, rb * 0.2f, 4, bark, barkMode);
            leafBlob(e2 + glm::vec3(0, lr * 0.2f, 0), lr * r.range(0.55f, 0.75f), 0.7f);
        }
    }

    // Crown on top of the leader, sitting between the scaffold leaf masses.
    float cr = r.range(0.20f, 0.26f) * sizeK;
    leafBlob(trunk.back() + glm::vec3(0, cr * 0.5f, 0), cr, r.range(0.75f, 0.95f));
    return v;
}

Verts makeBush(Rng& r) {
    Verts v;
    const glm::vec3 leaves(0.20f, 0.36f, 0.14f);
    int clumps = 2 + r.below(3);
    for (int i = 0; i < clumps; ++i) {
        float a = r.range(0.0f, 2.0f * kPi), d = i == 0 ? 0.0f : r.range(0.15f, 0.35f);
        float rad = i == 0 ? r.range(0.38f, 0.5f) : r.range(0.2f, 0.32f);
        blob(v, {std::cos(a) * d, rad * 0.6f, std::sin(a) * d},
             {rad, rad * r.range(0.6f, 0.85f), rad}, 0.18f,
             leaves * r.range(0.88f, 1.12f), kLeaf, r.range(0.0f, 100.0f));
    }
    return v;
}

Verts makeFlower(Rng&) {
    Verts v;
    const glm::vec3 stem(0.25f, 0.45f, 0.18f);
    limb(v, {0, 0, 0}, {0, 0.38f, 0}, 0.025f, 0.018f, 4, stem);
    blob(v, {0.0f, 0.42f, 0.0f}, {0.12f, 0.05f, 0.12f}, 0.0f, glm::vec3(1.0f), kTint);          // petals
    blob(v, {0.0f, 0.45f, 0.0f}, {0.04f, 0.03f, 0.04f}, 0.0f, glm::vec3(0.95f, 0.8f, 0.2f));   // center
    return v;
}

Verts makeGrass(Rng&) {
    Verts v;
    const glm::vec3 col(0.30f, 0.50f, 0.20f);
    for (int i = 0; i < 5; ++i) {
        float a = i * 2.4f;                      // golden-angle spread
        glm::vec3 dir(std::cos(a), 0.0f, std::sin(a));
        glm::vec3 side(-dir.z, 0.0f, dir.x);
        glm::vec3 base = dir * 0.06f;
        glm::vec3 tip = base + dir * (0.12f + 0.04f * i) + glm::vec3(0, 0.45f + 0.08f * (i % 3), 0);
        glm::vec3 up(0, 1, 0);
        // Thin blades: use an upward normal so they light like the ground.
        v.push_back({base - side * 0.035f, up, col * 0.75f, kPlain});
        v.push_back({base + side * 0.035f, up, col * 0.75f, kPlain});
        v.push_back({tip, up, col * 1.15f, kPlain});
    }
    return v;
}

Verts makeRock(Rng& r) {
    Verts v;
    const glm::vec3 greys[] = {{0.47f, 0.45f, 0.43f}, {0.50f, 0.47f, 0.42f}, {0.42f, 0.43f, 0.45f}};
    glm::vec3 col = greys[r.below(3)];
    blob(v, {0.0f, 0.12f, 0.0f}, {r.range(0.45f, 0.7f), r.range(0.3f, 0.5f), r.range(0.4f, 0.6f)},
         r.range(0.2f, 0.35f), col, kPlain, r.range(0.0f, 100.0f));
    if (r.next() < 0.35f) { // smaller rock leaning against it
        float a = r.range(0.0f, 2.0f * kPi);
        blob(v, {std::cos(a) * 0.45f, 0.05f, std::sin(a) * 0.45f}, glm::vec3(r.range(0.2f, 0.3f)),
             0.3f, col * 0.95f, kPlain, r.range(0.0f, 100.0f));
    }
    return v;
}

// Palm: curved, ring-banded trunk; drooping V-folded fronds; a few coconuts.
Verts makePalm(Rng& r) {
    Verts v;
    const glm::vec3 barkA(0.52f, 0.40f, 0.27f), barkB(0.42f, 0.32f, 0.21f);
    const glm::vec3 frond(0.24f, 0.48f, 0.17f);

    // Trunk bends along +x, more toward the top.
    const float bend = r.range(0.10f, 0.28f);
    const int   segs = 9;
    std::vector<glm::vec3> pts;
    std::vector<float> radii;
    std::vector<glm::vec3> cols;
    for (int i = 0; i <= segs; ++i) {
        float t = static_cast<float>(i) / segs;
        pts.push_back({bend * t * t, -0.06f + t * 0.92f, 0.0f});
        radii.push_back(0.045f - 0.015f * t);
        if (i < segs) cols.push_back(i % 2 ? barkB : barkA);   // ring bands
    }
    tube(v, pts, radii, 6, barkA, kPlain, &cols);
    const glm::vec3 top = pts.back();

    // Fronds: arc out and droop; each is a strip folded into a shallow V.
    const int fronds = 7 + r.below(3);
    const float phase = r.range(0.0f, 2.0f * kPi);
    const glm::vec3 up(0, 1, 0);
    for (int f = 0; f < fronds; ++f) {
        float a   = phase + 2.0f * kPi * f / fronds + r.range(-0.2f, 0.2f);
        float len = r.range(0.38f, 0.50f);
        float lift = r.range(0.05f, 0.20f);        // initial upward angle
        glm::vec3 out(std::cos(a), 0.0f, std::sin(a));
        glm::vec3 side(-out.z, 0.0f, out.x);
        glm::vec3 col = frond * r.range(0.85f, 1.12f);

        const int k = 6;
        glm::vec3 c[k + 1], l[k + 1], rr[k + 1];
        for (int i = 0; i <= k; ++i) {
            float s = static_cast<float>(i) / k;
            glm::vec3 center = top + out * (len * s) + up * (len * (lift * s - 0.55f * s * s));
            float w = 0.075f * std::sin(kPi * std::min(1.0f, s * 1.15f)) + 0.005f;
            c[i]  = center + up * (w * 0.35f);       // fold: spine sits higher than edges
            l[i]  = center + side * w;
            rr[i] = center - side * w;
        }
        for (int i = 0; i < k; ++i) {
            glm::vec3 below = (c[i] + c[i + 1]) * 0.5f - up;   // normals face up
            tri(v, c[i], l[i], l[i + 1], col, below, kLeaf);
            tri(v, c[i], l[i + 1], c[i + 1], col, below, kLeaf);
            tri(v, c[i], rr[i + 1], rr[i], col * 0.9f, below, kLeaf);
            tri(v, c[i], c[i + 1], rr[i + 1], col * 0.9f, below, kLeaf);
        }
    }

    // Coconuts tucked under the crown.
    int nuts = 2 + r.below(3);
    for (int i = 0; i < nuts; ++i) {
        float a = r.range(0.0f, 2.0f * kPi);
        blob(v, top + glm::vec3(std::cos(a) * 0.035f, -0.04f, std::sin(a) * 0.035f),
             glm::vec3(0.028f), 0.0f, glm::vec3(0.36f, 0.26f, 0.13f), kPlain);
    }
    return v;
}

// Shells (real size in meters; instance scale ~1). Color comes from the instance tint.
Verts makeShell(int variant) {
    Verts v;
    const glm::vec3 white(1.0f);
    if (variant % 2 == 0) {
        // Scallop: ribbed fan, hinge at the origin.
        const int ribs = 8;
        const float R = 0.07f;
        glm::vec3 hinge(0.0f, 0.004f, 0.0f), dome(0.0f, 0.02f, R * 0.45f);
        for (int i = 0; i < ribs; ++i) {
            float a0 = kPi * (0.1f + 0.8f * i / ribs), a1 = kPi * (0.1f + 0.8f * (i + 1) / ribs);
            glm::vec3 e0(std::cos(a0) * R, 0.0f, std::sin(a0) * R);
            glm::vec3 e1(std::cos(a1) * R, 0.0f, std::sin(a1) * R);
            glm::vec3 ridge = (e0 + e1) * 0.5f + glm::vec3(0, 0.012f, 0);
            glm::vec3 below(0, -1, 0);
            tri(v, hinge, e0, ridge, white, below, kTint);
            tri(v, hinge, ridge, e1, white * 0.88f, below, kTint);
            tri(v, e0, ridge, dome, white, below, kTint);
            tri(v, ridge, e1, dome, white * 0.88f, below, kTint);
        }
    } else {
        // Conch-ish: a cone lying on its side with a fat end.
        limb(v, {-0.04f, 0.03f, 0.0f}, {0.07f, 0.015f, 0.0f}, 0.035f, 0.0f, 6, white, kTint);
        blob(v, {-0.045f, 0.03f, 0.0f}, glm::vec3(0.03f), 0.15f, white * 0.9f, kTint, 3.0f);
    }
    return v;
}

// Crab (real size in meters, ~0.35 m wide; slightly oversized so it reads in ASCII).
// Faces local +x (claws in front); walks sideways along local z.
Verts makeCrab() {
    Verts v;
    const glm::vec3 shell(0.85f, 0.30f, 0.15f), dark(0.55f, 0.18f, 0.10f), eye(0.05f);
    blob(v, {0.0f, 0.09f, 0.0f}, {0.11f, 0.05f, 0.16f}, 0.08f, shell, kPlain, 5.0f);   // body
    for (int s = -1; s <= 1; s += 2) {
        float z = 0.08f * s;
        // Eyes on stalks
        limb(v, {0.07f, 0.11f, z * 0.5f}, {0.09f, 0.16f, z * 0.6f}, 0.008f, 0.006f, 4, dark);
        blob(v, {0.09f, 0.165f, z * 0.6f}, glm::vec3(0.014f), 0.0f, eye, kPlain);
        // Claw arm + pincer
        limb(v, {0.06f, 0.08f, z * 1.4f}, {0.16f, 0.10f, z * 1.9f}, 0.018f, 0.014f, 5, shell);
        blob(v, {0.20f, 0.11f, z * 2.0f}, {0.05f, 0.035f, 0.03f}, 0.1f, shell, kPlain, 6.0f + s);
        // Legs: 3 per side, bent down to the ground
        for (int i = 0; i < 3; ++i) {
            float x = -0.05f + 0.045f * i;
            glm::vec3 hip(x, 0.08f, 0.12f * s), knee(x - 0.02f, 0.11f, 0.22f * s), foot(x - 0.03f, 0.0f, 0.27f * s);
            limb(v, hip, knee, 0.011f, 0.009f, 4, dark);
            limb(v, knee, foot, 0.009f, 0.004f, 4, dark);
        }
    }
    return v;
}

// Deer (meters; adult ~0.9 m at the shoulder). Faces local +x. Each part has its
// joint at the origin: body = ground below its center, legs = hip, neck = base,
// head = top of the neck. Posing happens in uploadDeer(). Smooth (unjittered)
// low-poly shapes; colors follow a white-tailed deer: tan coat, pale belly,
// white throat and rump patches, dark nose and hooves.
const glm::vec3 kDeerCoat(0.58f, 0.40f, 0.24f), kDeerBelly(0.86f, 0.80f, 0.70f),
                kDeerWhite(0.93f, 0.91f, 0.86f), kDeerDark(0.12f, 0.09f, 0.07f),
                kAntler(0.84f, 0.76f, 0.60f);

// Append `src` rotated about the x axis by `angle`, then moved by `offset`.
void appendRotX(Verts& v, const Verts& src, float angle, glm::vec3 offset) {
    float c = std::cos(angle), s = std::sin(angle);
    auto rx = [&](glm::vec3 p) { return glm::vec3(p.x, c * p.y - s * p.z, s * p.y + c * p.z); };
    for (Vertex x : src) {
        x.pos = rx(x.pos) + offset;
        x.normal = rx(x.normal);
        v.push_back(x);
    }
}

Verts makeDeerBody(bool fawn) {
    Verts v;
    // Barrel (centered at y = 0.95 for the fawn-spot shader; see fawnSpots()).
    blob(v, {0.0f, 0.95f, 0.0f}, {0.48f, 0.20f, 0.16f}, 0.0f, kDeerCoat, fawn ? kSpots : kPlain);
    blob(v, {0.34f, 0.97f, 0.0f}, {0.20f, 0.22f, 0.15f}, 0.0f, kDeerCoat);   // chest / withers
    blob(v, kDeerNeckBase, {0.14f, 0.14f, 0.12f}, 0.0f, kDeerCoat);          // collar at the neck joint
    blob(v, {-0.34f, 0.98f, 0.0f}, {0.20f, 0.22f, 0.15f}, 0.0f, kDeerCoat);  // haunches
    blob(v, {0.02f, 0.80f, 0.0f}, {0.34f, 0.08f, 0.12f}, 0.0f, kDeerBelly);  // pale belly
    blob(v, {-0.50f, 0.99f, 0.0f}, {0.05f, 0.13f, 0.11f}, 0.0f, kDeerWhite); // rump patch
    blob(v, {-0.55f, 1.09f, 0.0f}, {0.05f, 0.09f, 0.045f}, 0.0f, kDeerCoat); // tail
    blob(v, {-0.57f, 1.06f, 0.0f}, {0.035f, 0.07f, 0.04f}, 0.0f, kDeerWhite);
    return v;
}

// Front leg: nearly straight with a slight forward knee. Hind leg: big thigh, stifle
// forward, then the hock angles back - the classic deer silhouette.
Verts makeDeerLeg(bool hind) {
    Verts v;
    if (hind) {
        tube(v, {{0.0f, 0.06f, 0.0f}, {0.06f, -0.30f, 0.0f}, {-0.08f, -0.52f, 0.0f}, {-0.03f, -0.77f, 0.0f}},
             {0.095f, 0.045f, 0.028f, 0.022f}, 6, kDeerCoat);
        limb(v, {-0.03f, -0.76f, 0.0f}, {-0.01f, -0.83f, 0.0f}, 0.027f, 0.024f, 5, kDeerDark);
    } else {
        tube(v, {{0.0f, 0.06f, 0.0f}, {0.02f, -0.36f, 0.0f}, {0.0f, -0.62f, 0.0f}, {0.01f, -0.77f, 0.0f}},
             {0.07f, 0.035f, 0.024f, 0.022f}, 6, kDeerCoat);
        limb(v, {0.01f, -0.76f, 0.0f}, {0.03f, -0.83f, 0.0f}, 0.027f, 0.024f, 5, kDeerDark);
    }
    return v;
}

Verts makeDeerNeck() {
    Verts v;
    // Rounded joint at the pivot: looks the same at any neck angle, so lowering the
    // head never exposes the tube's end against the chest.
    blob(v, glm::vec3(0.0f), {0.125f, 0.125f, 0.115f}, 0.0f, kDeerCoat);
    tube(v, {{0.0f, 0.0f, 0.0f}, {0.08f, 0.24f, 0.0f}, kDeerNeckTop},
         {0.115f, 0.085f, 0.062f}, 7, kDeerCoat);
    blob(v, {0.19f, 0.40f, 0.0f}, {0.035f, 0.06f, 0.045f}, 0.0f, kDeerWhite);   // throat patch
    return v;
}

Verts makeDeerHead(bool antlers) {
    Verts v;
    blob(v, {0.06f, 0.03f, 0.0f}, {0.11f, 0.08f, 0.07f}, 0.0f, kDeerCoat);           // skull
    tube(v, {{0.10f, 0.01f, 0.0f}, {0.22f, -0.03f, 0.0f}, {0.30f, -0.06f, 0.0f}},
         {0.06f, 0.045f, 0.032f}, 6, kDeerCoat);                                       // muzzle
    blob(v, {0.31f, -0.06f, 0.0f}, glm::vec3(0.03f), 0.0f, kDeerDark);               // nose
    blob(v, {0.25f, -0.08f, 0.0f}, {0.05f, 0.02f, 0.035f}, 0.0f, kDeerWhite);        // chin
    Verts ear;
    blob(ear, glm::vec3(0.0f, 0.08f, 0.0f), {0.04f, 0.085f, 0.016f}, 0.0f, kDeerCoat);
    for (int s = -1; s <= 1; s += 2) {
        float z = static_cast<float>(s);
        blob(v, {0.10f, 0.06f, 0.06f * z}, glm::vec3(0.02f), 0.0f, kDeerDark);        // eye
        appendRotX(v, ear, 0.75f * z, {-0.02f, 0.08f, 0.05f * z});                   // big ears, out
        if (!antlers) continue;
        // Main beam sweeping up, out and forward, with three tines (oversized to read in ASCII).
        tube(v, {{0.0f, 0.09f, 0.04f * z}, {-0.05f, 0.30f, 0.16f * z},
                 {0.03f, 0.50f, 0.24f * z}, {0.22f, 0.60f, 0.18f * z}},
             {0.024f, 0.02f, 0.015f, 0.007f}, 5, kAntler);
        limb(v, {-0.03f, 0.22f, 0.12f * z}, {0.08f, 0.32f, 0.13f * z}, 0.013f, 0.005f, 4, kAntler);
        limb(v, {0.0f, 0.45f, 0.23f * z}, {0.04f, 0.67f, 0.22f * z}, 0.013f, 0.005f, 4, kAntler);
        limb(v, {0.13f, 0.56f, 0.22f * z}, {0.17f, 0.74f, 0.19f * z}, 0.011f, 0.004f, 4, kAntler);
    }
    return v;
}

Verts makeVariant(int kind, int variant, Rng& r) {
    if (kind == Vegetation::Deer) {
        switch (variant) {
            case kDeerBody:     return makeDeerBody(false);
            case kDeerFawnBody: return makeDeerBody(true);
            case kDeerFrontLeg: return makeDeerLeg(false);
            case kDeerHindLeg:  return makeDeerLeg(true);
            case kDeerNeck:     return makeDeerNeck();
            case kDeerHeadDoe:  return makeDeerHead(false);
            default:            return makeDeerHead(true);
        }
    }
    switch (kind) {
        case Vegetation::Pine:      return makePine(r);
        case Vegetation::Broadleaf: return makeBroadleaf(r, variant < 2);   // 2 of 6 are birch
        case Vegetation::Bush:      return makeBush(r);
        case Vegetation::Flower:    return makeFlower(r);
        case Vegetation::Grass:     return makeGrass(r);
        case Vegetation::Palm:      return makePalm(r);
        case Vegetation::Shell:     return makeShell(variant);
        case Vegetation::Crab:      return makeCrab();
        default:                    return makeRock(r);
    }
}

} // namespace

// ---------------------------------------------------------------- class

const char* Vegetation::kindName(Kind k) {
    static const char* names[KindCount] = {"Pines", "Broadleaf", "Bushes", "Flowers", "Grass", "Rocks", "Palms", "Shells", "Crabs", "Deer"};
    return names[k];
}

size_t Vegetation::instanceCount(Kind k) const {
    if (k == Deer) return deer_.size();   // deer are drawn as several parts each
    size_t n = 0;
    for (const Mesh& m : meshes_[k]) n += m.instanceCount;
    return n;
}

Vegetation::~Vegetation() { destroyMeshes(); }

void Vegetation::destroyMeshes() {
    for (auto& list : meshes_) {
        for (auto& m : list) {
            if (m.instVbo) glDeleteBuffers(1, &m.instVbo);
            if (m.vbo) glDeleteBuffers(1, &m.vbo);
            if (m.vao) glDeleteVertexArrays(1, &m.vao);
        }
        list.clear();
    }
    built_ = false;
}

void Vegetation::buildMeshes(uint32_t seed) {
    destroyMeshes();
    const float sway[KindCount] = {0.015f, 0.02f, 0.02f, 0.06f, 0.08f, 0.0f, 0.03f, 0.0f, 0.0f, 0.0f};
    //                         Pine  Broad  Bush   Flower Grass Rock   Palm  Shell Crab  Deer
    const float ao[KindCount] = {0.9f, 0.85f, 0.45f, 0.0f,  0.4f, 0.35f, 0.5f, 0.0f, 0.0f, 0.0f};

    for (int k = 0; k < KindCount; ++k) {
        for (int var = 0; var < kVariants[k]; ++var) {
            Rng rng(seed * 7919u + static_cast<uint32_t>(k) * 1000u + static_cast<uint32_t>(var) + 17u);
            Verts src = makeVariant(k, var, rng);

            Mesh m;
            m.sway = sway[k];
            m.ao = ao[k];
            m.vertexCount = static_cast<GLsizei>(src.size());
            glGenVertexArrays(1, &m.vao);
            glGenBuffers(1, &m.vbo);
            glGenBuffers(1, &m.instVbo);
            glBindVertexArray(m.vao);

            glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
            glBufferData(GL_ARRAY_BUFFER, src.size() * sizeof(Vertex), src.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));
            glEnableVertexAttribArray(3);
            glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, mode));

            glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
            glEnableVertexAttribArray(4); // pos + scale
            glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, pos));
            glEnableVertexAttribArray(5); // rotation, variation, stretch, lean
            glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, rotation));
            glEnableVertexAttribArray(6); // tint
            glVertexAttribPointer(6, 3, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, tint));
            glVertexAttribDivisor(4, 1);
            glVertexAttribDivisor(5, 1);
            glVertexAttribDivisor(6, 1);
            glEnableVertexAttribArray(7); // tilt (pitch, roll)
            glVertexAttribPointer(7, 2, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, tilt));
            glVertexAttribDivisor(7, 1);
            glBindVertexArray(0);

            meshes_[k].push_back(m);
        }
    }
    meshSeed_ = seed;
    built_ = true;
}

void Vegetation::generate(const Terrain& terrain, const VegetationParams& p) {
    const uint32_t seed = terrain.params().seed;
    if (!built_ || seed != meshSeed_) buildMeshes(seed);
    crabs_.clear();
    herds_.clear();
    deer_.clear();

    std::array<std::vector<Instance>, KindCount> inst;

    if (p.enabled) {
        const TerrainParams& tp = terrain.params();
        const float half   = tp.size * 0.5f;
        const float hs     = tp.heightScale;
        const float waterN = tp.waterLevel;          // normalized water level

        PerlinNoise forestNoise(seed + 101), patchNoise(seed + 202), colorNoise(seed + 303),
                    clearingNoise(seed + 404);

        // Noise is sampled in world space (+offset) so features stay put when panning.
        auto forestField = [&](float x, float z) {
            return forestNoise.fbm((x + tp.offset.x) * p.forestScale,
                                   (z + tp.offset.y) * p.forestScale, 3, 0.5f, 2.0f);
        };
        auto clearingField = [&](float x, float z) {
            float s = p.forestScale * 4.0f;   // glades are smaller than forests
            return clearingNoise.fbm((x + tp.offset.x) * s, (z + tp.offset.y) * s, 2, 0.5f, 2.0f);
        };

        // Noise values cluster around 0, so a fixed cutoff gives unpredictable coverage.
        // Instead sample the field over dry land and take the matching percentile:
        // `fraction` of land ends up above the returned threshold.
        auto thresholdFor = [&](auto&& field, float fraction, float& spread) {
            std::vector<float> samples;
            const int g = 96;
            for (int iz = 0; iz < g; ++iz)
                for (int ix = 0; ix < g; ++ix) {
                    float x = -half + (ix + 0.5f) * tp.size / g;
                    float z = -half + (iz + 0.5f) * tp.size / g;
                    if (terrain.heightAt(x, z) / hs > waterN + 0.01f) samples.push_back(field(x, z));
                }
            if (samples.size() < 16) { spread = 0.1f; return 1.0f; }
            std::sort(samples.begin(), samples.end());
            auto at = [&](float q) {
                size_t i = static_cast<size_t>(std::clamp(q, 0.0f, 1.0f) * (samples.size() - 1));
                return samples[i];
            };
            spread = at(0.9f) - at(0.1f);    // natural scale of this field's variation
            if (fraction <= 0.0f) return samples.back() + 1.0f;
            if (fraction >= 1.0f) return samples.front() - 1.0f;
            return at(1.0f - fraction);
        };

        float forestSpread = 0.1f, clearSpread = 0.1f;
        const float forestThr = thresholdFor(forestField, p.forestCoverage, forestSpread);
        const float clearThr  = thresholdFor(clearingField, p.clearings, clearSpread);
        const float edge = std::max(0.02f, p.forestEdge * 0.5f) * forestSpread;

        // 1 deep in a forest, 0 in open land or a clearing.
        auto forestMask = [&](float x, float z) {
            float fm = smoothstep(forestThr - edge, forestThr + edge, forestField(x, z));
            if (fm <= 0.0f || p.clearings <= 0.0f) return fm;
            float glade = smoothstep(clearThr - 0.08f * clearSpread, clearThr + 0.08f * clearSpread,
                                     clearingField(x, z));
            return fm * (1.0f - glade);
        };

        // Scatter on a jittered grid; `fn` decides acceptance and fills the instance.
        auto scatter = [&](int kind, float cell, auto&& fn) {
            // Keep candidate count bounded for large worlds.
            float cells = tp.size / cell;
            if (cells * cells > 300000.0f) cell = tp.size / std::sqrt(300000.0f);
            int count = static_cast<int>(tp.size / cell);
            Rng rng(seed * 2654435761u + static_cast<uint32_t>(kind) * 97u + 1u);
            for (int gz = 0; gz < count; ++gz) {
                for (int gx = 0; gx < count; ++gx) {
                    float x = -half + (gx + rng.next()) * cell;
                    float z = -half + (gz + rng.next()) * cell;
                    float roll = rng.next();
                    uint32_t variant = rng.m();
                    float y = terrain.heightAt(x, z);
                    float h = y / hs;
                    if (h <= waterN + 0.01f) continue;           // never in water
                    glm::vec3 n = terrain.normalAt(x, z);
                    Instance in{{x, y, z}, 1.0f, rng.range(0.0f, 2.0f * kPi),
                                rng.range(0.85f, 1.15f), 1.0f, 0.0f, glm::vec3(1.0f), glm::vec2(0.0f), variant};
                    if (fn(in, h, n.y, roll, rng)) inst[kind].push_back(in);
                }
            }
        };

        // Grass band: above the beach, below the rock line.
        auto lowland = [&](float h) {
            return smoothstep(waterN + 0.03f, waterN + 0.07f, h) * (1.0f - smoothstep(0.35f, 0.5f, h));
        };

        // Leaf tints: mostly greens of different shades, rare early-autumn yellow.
        auto leafTint = [](Rng& rng, bool allowAutumn) {
            const glm::vec3 tints[] = {{1.0f, 1.0f, 1.0f}, {0.85f, 0.95f, 0.85f}, {1.12f, 1.08f, 0.80f},
                                       {0.80f, 0.90f, 1.00f}, {1.05f, 1.0f, 0.9f}};
            glm::vec3 t = tints[rng.below(5)] * rng.range(0.9f, 1.1f);
            if (allowAutumn && rng.next() < 0.04f) t = glm::vec3(1.7f, 1.0f, 0.45f);
            return t;
        };

        // Trees
        // Species map: large patches of conifer / broadleaf / mixed forest,
        // with conifers favoured on higher ground.
        PerlinNoise speciesNoise(seed + 505);
        auto pineShare = [&](float x, float z, float h) {
            float s = speciesNoise.fbm((x + tp.offset.x) * p.forestScale * 1.5f,
                                       (z + tp.offset.y) * p.forestScale * 1.5f, 2, 0.5f, 2.0f);
            float share = s * 2.5f + (p.coniferShare - 0.5f) * 2.0f + 0.5f + 0.6f * smoothstep(0.0f, 0.3f, h);
            return std::clamp(share, 0.0f, 1.0f);
        };

        scatter(Pine, 3.2f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.82f || terrain.isIsland(in.pos.x, in.pos.z)) return false;  // islands get palms
            float fm = forestMask(in.pos.x, in.pos.z);
            // Trees from just above the beach up to the treeline.
            float habitat = smoothstep(waterN + 0.03f, waterN + 0.07f, h) * (1.0f - smoothstep(0.5f, 0.62f, h));
            float prob = (0.45f * p.forestDensity * fm + 0.03f * p.openTreeDensity * (1.0f - fm)) * habitat;
            if (roll >= prob) return false;
            bool pine = rng.next() < pineShare(in.pos.x, in.pos.z, h);
            in.scale   = pine ? rng.range(6.0f, 11.0f) : rng.range(5.0f, 9.0f);
            in.stretch = pine ? rng.range(0.92f, 1.08f) : rng.range(0.85f, 1.3f);
            in.lean    = pine ? rng.range(-0.015f, 0.015f) : rng.range(-0.06f, 0.06f); // pines grow straight
            in.tint    = pine ? glm::vec3(rng.range(0.92f, 1.08f)) : leafTint(rng, true);
            in.pos.y  -= 0.3f;
            if (!pine) inst[Broadleaf].push_back(in);
            return pine;
        });

        // Bushes: mostly along forest edges
        scatter(Bush, 4.0f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.8f) return false;
            float fm = forestMask(in.pos.x, in.pos.z);
            float edge = fm * (1.0f - fm) * 4.0f;
            float prob = (0.35f * edge + 0.04f) * p.bushDensity * lowland(h);
            if (terrain.isIsland(in.pos.x, in.pos.z))   // only on the grassy middle of islands
                prob *= (h > waterN + kIslandSandTop) ? 0.3f : 0.0f;
            if (roll >= prob) return false;
            in.scale   = rng.range(1.2f, 2.6f);
            in.stretch = rng.range(0.8f, 1.4f);
            in.tint    = leafTint(rng, false);
            in.pos.y  -= 0.15f;
            return true;
        });

        // Flowers: meadow patches, one dominant color per patch
        const glm::vec3 palette[] = {
            {0.95f, 0.95f, 0.92f}, {0.98f, 0.85f, 0.20f}, {0.62f, 0.38f, 0.85f},
            {0.92f, 0.32f, 0.42f}, {0.38f, 0.52f, 0.95f}, {0.98f, 0.55f, 0.18f}};
        const int paletteN = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
        scatter(Flower, 1.1f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.88f || terrain.isIsland(in.pos.x, in.pos.z)) return false;
            float wx = in.pos.x + tp.offset.x, wz = in.pos.z + tp.offset.y;
            float meadow = (1.0f - forestMask(in.pos.x, in.pos.z)) * lowland(h)
                           * (1.0f - smoothstep(0.2f, 0.3f, h));
            float patch = patchNoise.fbm(wx * 0.04f, wz * 0.04f, 2, 0.5f, 2.0f) * 0.5f + 0.5f;
            float prob = 0.7f * p.flowerDensity * meadow * smoothstep(0.55f, 0.72f, patch);
            if (roll >= prob) return false;
            float c = colorNoise.noise(wx * 0.02f, wz * 0.02f) * 0.5f + 0.5f;
            int idx = std::clamp(static_cast<int>(c * paletteN), 0, paletteN - 1);
            if (rng.next() < 0.12f) idx = rng.below(paletteN);
            in.tint  = palette[idx];
            in.scale = rng.range(0.6f, 1.0f);
            in.lean  = rng.range(-0.15f, 0.15f);
            return true;
        });

        // Grass tufts
        scatter(Grass, 0.9f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.75f) return false;
            float prob = 0.55f * p.grassDensity * lowland(h);
            if (terrain.isIsland(in.pos.x, in.pos.z))   // no grass on island sand
                prob *= (h > waterN + kIslandSandTop) ? 0.5f : 0.0f;
            if (roll >= prob) return false;
            in.scale     = rng.range(0.6f, 1.3f);
            in.variation = rng.range(0.75f, 1.2f);
            in.stretch   = rng.range(0.8f, 1.3f);
            in.lean      = rng.range(-0.15f, 0.15f);
            return true;
        });

        // Rocks: steep slopes, high ground, scattered boulders
        scatter(Rock, 6.0f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            float slope = 1.0f - ny;
            float prob = (0.03f + 0.35f * smoothstep(0.15f, 0.45f, slope)
                          + 0.12f * smoothstep(0.35f, 0.6f, h)) * p.rockDensity;
            if (roll >= prob) return false;
            in.scale     = rng.range(0.8f, 3.5f);
            in.variation = rng.range(0.8f, 1.15f);
            in.stretch   = rng.range(0.75f, 1.35f);
            return true;
        });

        // ---- Island biome ----

        // Palms: anywhere on an island above the waterline, beach included.
        scatter(Palm, 4.0f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.75f || h < waterN + 0.008f || !terrain.isIsland(in.pos.x, in.pos.z)) return false;
            if (roll >= 0.12f * p.palmDensity) return false;
            in.scale   = rng.range(5.0f, 8.0f);
            in.stretch = rng.range(0.9f, 1.15f);
            in.tint    = glm::vec3(rng.range(0.9f, 1.1f));
            in.pos.y  -= 0.1f;
            return true;
        });

        // Shells on beaches: plenty on islands, a few on mainland beaches.
        const glm::vec3 shellColors[] = {{0.96f, 0.91f, 0.82f}, {0.95f, 0.76f, 0.72f}, {0.97f, 0.97f, 0.95f},
                                         {0.86f, 0.72f, 0.55f}, {0.98f, 0.84f, 0.66f}};
        scatter(Shell, 1.2f, [&](Instance& in, float, float ny, float roll, Rng& rng) {
            if (ny < 0.8f || !onBeach(terrain, in.pos.x, in.pos.z)) return false;
            float prob = p.shellDensity * (terrain.isIsland(in.pos.x, in.pos.z) ? 0.22f : 0.03f);
            if (roll >= prob) return false;
            in.tint  = shellColors[rng.below(5)];
            in.scale = rng.range(1.2f, 2.2f);                // ~0.15-0.3 m: big enough to spot
            // Lie flat on the sand: tilt to the ground under the shell's footprint.
            GroundFit g = fitGround(terrain, in.pos.x, in.pos.z, in.rotation,
                                    0.07f * in.scale, 0.07f * in.scale);
            in.tilt  = {g.pitch, g.roll};
            in.pos.y = g.y + 0.003f;
            return true;
        });

        // Crabs: island beaches only. Turned into animated agents below.
        scatter(Crab, 3.0f, [&](Instance& in, float, float, float roll, Rng& rng) {
            if (!terrain.isIsland(in.pos.x, in.pos.z) || !onBeach(terrain, in.pos.x, in.pos.z)) return false;
            if (roll >= 0.06f * p.crabDensity) return false;
            in.scale = rng.range(1.0f, 1.5f);
            return true;
        });
        for (const Instance& in : inst[Crab]) {
            CrabAgent c;
            c.pos = {in.pos.x, in.pos.z};
            c.yaw = c.targetYaw = in.rotation;
            c.side = (in.variant & 1u) ? 1.0f : -1.0f;
            c.speed = 0.8f;
            c.timer = 0.5f + static_cast<float>(in.variant % 1000u) / 500.0f;
            c.moveLeft = 0.0f;
            c.depth = 0.0f;
            c.state = CrabState::Idle;
            c.scale = in.scale;
            c.variation = in.variation;
            c.bobPhase = static_cast<float>(in.variant % 628u) / 100.0f;
            c.pitch = c.roll = 0.0f;
            crabs_.push_back(c);
        }
        crabRng_ = seed * 747796405u + 2891336453u;

        // ---- Deer herds on mainland grassland ----
        {
            Rng rng(seed * 2246822519u + 77u);
            const float cell = 40.0f;
            int count = static_cast<int>(tp.size / cell);
            for (int gz = 0; gz < count; ++gz)
                for (int gx = 0; gx < count; ++gx) {
                    glm::vec2 c(-half + (gx + rng.next()) * cell, -half + (gz + rng.next()) * cell);
                    float roll = rng.next();
                    if (roll >= 0.4f * p.deerDensity || !deerCanStand(terrain, c)) continue;
                    if (forestMask(c.x, c.y) > 0.8f) continue;           // not deep in the woods
                    Herd h{c, c, rng.range(5.0f, 20.0f), 0.0f};
                    int herdIdx = static_cast<int>(herds_.size());
                    herds_.push_back(h);
                    int size = 2 + rng.below(4);                        // 2..5
                    bool buck = rng.next() < 0.6f;
                    int fawns = std::min(rng.below(3), size - 1);
                    for (int i = 0; i < size; ++i) {
                        DeerAgent d{};
                        d.type = (i == 0 && buck) ? DeerType::Buck
                               : (i >= size - fawns ? DeerType::Fawn : DeerType::Doe);
                        // Herd spot: random, but at least ~2 m from the others already placed.
                        for (int tries = 0; tries < 12; ++tries) {
                            float a = rng.range(0.0f, 2.0f * kPi), rad = rng.range(1.0f, 5.5f);
                            d.offset = glm::vec2(std::cos(a), std::sin(a)) * rad;
                            bool ok = true;
                            for (size_t o = deer_.size() - static_cast<size_t>(i); o < deer_.size(); ++o)
                                if (glm::length(deer_[o].offset - d.offset) < 2.0f) ok = false;
                            if (ok) break;
                        }
                        d.pos = c + d.offset;
                        if (!deerCanStand(terrain, d.pos)) d.pos = c;
                        d.herd = herdIdx;
                        d.yaw = d.targetYaw = rng.range(0.0f, 2.0f * kPi);
                        d.state = rng.next() < 0.6f ? DeerState::Graze : DeerState::Stand;
                        d.timer = rng.range(1.0f, 10.0f);
                        d.liftTimer = rng.range(2.0f, 6.0f);
                        // ~15% oversized so they read at ASCII resolution.
                        d.scale = d.type == DeerType::Buck ? rng.range(1.2f, 1.3f)
                                : d.type == DeerType::Fawn ? rng.range(0.6f, 0.7f)
                                                           : rng.range(1.05f, 1.15f);
                        d.variation = rng.range(0.85f, 1.1f);
                        d.phase = rng.range(0.0f, 2.0f * kPi);
                        d.neck = d.state == DeerState::Graze ? -2.0f : 0.1f;
                        d.noticeTimer = -1.0f;
                        d.calmTimer = 0.0f;
                        d.head = d.state == DeerState::Graze ? 0.6f : 0.0f;
                        deer_.push_back(d);
                    }
                }
            deerRng_ = seed * 1103515245u + 12345u;
        }
    }

    treePositions_.clear();
    for (int k : {Pine, Broadleaf, Palm})
        for (const Instance& in : inst[k]) treePositions_.push_back(in.pos);

    // Collision shapes sized from the meshes (trunk radius ~0.06-0.07 of scale,
    // rock ~0.5 wide and ~0.5 tall of scale), widened by the instance's stretch.
    std::vector<Collider> cols;
    for (const Instance& in : inst[Pine])
        cols.push_back({in.pos.x, in.pos.z, 0.075f * in.scale * in.stretch, in.pos.y + in.scale});
    for (const Instance& in : inst[Broadleaf])
        cols.push_back({in.pos.x, in.pos.z, 0.085f * in.scale * in.stretch, in.pos.y + in.scale});
    for (const Instance& in : inst[Rock])
        cols.push_back({in.pos.x, in.pos.z, 0.5f * in.scale * in.stretch, in.pos.y + 0.45f * in.scale});
    for (const Instance& in : inst[Palm])   // trunk base (top bends away; good enough)
        cols.push_back({in.pos.x, in.pos.z, 0.045f * in.scale * in.stretch, in.pos.y + in.scale});
    colliders_.build(std::move(cols), terrain.params().size);

    // Bucket instances by mesh variant and upload (crabs are uploaded every frame).
    for (int k = 0; k < KindCount; ++k) {
        if (k == Crab || k == Deer) continue;
        auto& list = meshes_[k];
        std::vector<std::vector<Instance>> buckets(list.size());
        for (const Instance& in : inst[k]) buckets[in.variant % list.size()].push_back(in);
        for (size_t v = 0; v < list.size(); ++v) {
            Mesh& m = list[v];
            m.instanceCount = static_cast<GLsizei>(buckets[v].size());
            glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
            glBufferData(GL_ARRAY_BUFFER, buckets[v].size() * sizeof(Instance),
                         buckets[v].empty() ? nullptr : buckets[v].data(), GL_STATIC_DRAW);
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    uploadCrabs(terrain);
    uploadDeer(terrain);
}

// Sand between the waterline and the grass line (matches the terrain shader's sand
// band, which is much wider on islands).
bool Vegetation::onBeach(const Terrain& terrain, float x, float z) const {
    const TerrainParams& tp = terrain.params();
    float h = terrain.heightAt(x, z) / tp.heightScale;
    float top = terrain.isIsland(x, z) ? kIslandSandTop : kSandTop;
    return h > tp.waterLevel + 0.002f && h < tp.waterLevel + top;
}

// ---------------------------------------------------------------- crabs

void Vegetation::update(float dt, const Terrain& terrain, const glm::vec3& player) {
    time_ += dt;

    // Player ground velocity (ignore teleports such as entering walk mode).
    const glm::vec2 pp(player.x, player.z);
    glm::vec2 playerVel(0.0f);
    if (hasLastPlayer_ && dt > 0.0f) {
        glm::vec2 d = pp - lastPlayer_;
        if (glm::length(d) < 5.0f) playerVel = d / dt;
    }
    lastPlayer_ = pp;
    hasLastPlayer_ = true;

    updateDeer(dt, terrain, pp, playerVel);
    if (crabs_.empty()) return;

    auto rnd = [this]() {
        crabRng_ = crabRng_ * 1664525u + 1013904223u;
        return static_cast<float>(crabRng_ >> 8) * (1.0f / 16777216.0f);
    };

    // Tunables
    const float kWatchDist   = 7.0f;   // notice the player and turn to face them
    const float kBackOffDist = 2.0f;   // too close: sidestep away
    const float kBurrowSpeed = 7.5f;   // approaching faster than this (sprinting) -> burrow
    const float kTurnRate    = 4.0f;   // rad/s

    auto wrapPi = [](float a) {
        while (a >  kPi) a -= 2.0f * kPi;
        while (a < -kPi) a += 2.0f * kPi;
        return a;
    };
    auto canStand = [&](glm::vec2 q) {
        return onBeach(terrain, q.x, q.y) && terrain.isIsland(q.x, q.y) && !hitsObstacle(q, 0.15f);
    };

    for (CrabAgent& c : crabs_) {
        glm::vec2 toCrab = c.pos - pp;
        float dist = glm::length(toCrab);
        glm::vec2 away = dist > 1e-3f ? toCrab / dist : glm::vec2(1.0f, 0.0f);
        float approach = glm::dot(playerVel, away);          // player speed toward this crab

        // Yaw that faces the player (local +x = world (cos yaw, -sin yaw)).
        float faceYaw = std::atan2(away.y, -away.x);
        // Yaw whose sideways axis (world (sin yaw, cos yaw)) points away from the player.
        float sideAwayYaw = std::atan2(away.x, away.y);

        // ---- state transitions ----
        if (c.state == CrabState::Burrowed) {
            if (dist > kWatchDist) {
                c.timer -= dt;
                if (c.timer <= 0.0f) { c.state = CrabState::Idle; c.timer = 1.0f + rnd(); }
            } else {
                c.timer = 2.5f;                               // stay hidden while you're near
            }
        } else if (dist < 5.0f && approach > kBurrowSpeed) {
            c.state = CrabState::Burrowed;
            c.timer = 2.5f;
        } else if (c.state == CrabState::BackOff) {
            // keep backing off until moveLeft runs out (handled below)
        } else if (dist < kBackOffDist) {
            c.state = CrabState::BackOff;
            c.targetYaw = sideAwayYaw;
            c.side = 1.0f;
            c.speed = 1.3f;
            c.moveLeft = 1.5f;
        } else if (dist < kWatchDist) {
            // Keep a rough eye on the player: aim with some error, only re-aim when
            // they've drifted well off to the side, and fidget in between.
            float err = std::abs(wrapPi(faceYaw - c.targetYaw));
            if (c.state != CrabState::Watch) {
                c.state = CrabState::Watch;
                c.targetYaw = faceYaw + (rnd() - 0.5f) * 0.9f;
                c.timer = 0.6f + 1.2f * rnd();
            } else {
                c.timer -= dt;
                if (c.timer <= 0.0f) {
                    if (err > 0.8f) c.targetYaw = faceYaw + (rnd() - 0.5f) * 0.9f;   // re-aim
                    else            c.targetYaw += (rnd() - 0.5f) * 0.5f;            // fidget
                    c.timer = 0.8f + 1.8f * rnd();
                }
            }
        } else if (c.state == CrabState::Watch) {
            c.state = CrabState::Idle;                        // you left: relax
            c.timer = 1.0f + rnd();
        } else {
            c.timer -= dt;
            if (c.timer <= 0.0f) {
                if (c.state == CrabState::Walk) {
                    c.state = CrabState::Idle;
                    c.timer = 1.0f + 2.5f * rnd();
                } else {
                    c.state = CrabState::Walk;
                    c.timer = 0.6f + 1.5f * rnd();
                    c.side = rnd() < 0.5f ? -1.0f : 1.0f;
                    c.targetYaw = c.yaw + (rnd() - 0.5f) * 1.2f;
                    c.speed = 0.5f + 0.5f * rnd();
                }
            }
        }

        // ---- motion ----
        float dy = wrapPi(c.targetYaw - c.yaw);
        float maxTurn = (c.state == CrabState::Watch ? kTurnRate * 0.5f : kTurnRate) * dt;
        c.yaw = wrapPi(c.yaw + std::clamp(dy, -maxTurn, maxTurn));
        bool aligned = std::abs(dy) < 0.35f;                  // finish turning before walking

        if ((c.state == CrabState::Walk || c.state == CrabState::BackOff) && aligned) {
            glm::vec2 dir = c.side * glm::vec2(std::sin(c.yaw), std::cos(c.yaw));
            float step = c.speed * dt;
            glm::vec2 next = c.pos + dir * step;
            if (canStand(next)) {
                c.pos = next;
                if (c.state == CrabState::BackOff) {
                    c.moveLeft -= step;
                    if (c.moveLeft <= 0.0f) {
                        c.state = CrabState::Watch;
                        c.targetYaw = faceYaw + (rnd() - 0.5f) * 0.9f;
                        c.timer = 0.8f + rnd();
                    }
                }
            } else if (c.state == CrabState::BackOff) {
                // Blocked by water/grass: try other escape headings (other side,
                // then angled). If none work, stand ground and watch instead.
                const float tries[][2] = {{0.0f, -1.0f}, {0.6f, 1.0f}, {-0.6f, 1.0f},
                                          {0.6f, -1.0f}, {-0.6f, -1.0f}};
                bool found = false;
                for (const auto& t : tries) {
                    float yaw2 = c.yaw + t[0];
                    glm::vec2 d2 = t[1] * glm::vec2(std::sin(yaw2), std::cos(yaw2));
                    if (canStand(c.pos + d2 * 0.4f)) {   // a little room that way
                        c.targetYaw = yaw2;
                        c.side = t[1];
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    c.state = CrabState::Watch;
                    c.targetYaw = faceYaw + (rnd() - 0.5f) * 0.9f;
                    c.timer = 1.0f + rnd();
                }
            } else {
                c.side = -c.side;                             // bump into grass/water: go the other way
            }
        }

        // Ground-following tilt from the leg tips (smoothed so grid facets don't jitter it).
        GroundFit g = fitGround(terrain, c.pos.x, c.pos.y, c.yaw, kCrabHalfLen * c.scale, kCrabHalfWid * c.scale);
        float k = std::min(1.0f, dt * 10.0f);
        c.pitch += (g.pitch - c.pitch) * k;
        c.roll  += (g.roll  - c.roll)  * k;

        float targetDepth = c.state == CrabState::Burrowed ? 1.0f : 0.0f;
        float rate = c.state == CrabState::Burrowed ? 2.5f : 1.2f;   // dig fast, emerge slowly
        c.depth += std::clamp(targetDepth - c.depth, -rate * dt, rate * dt);
    }
    uploadCrabs(terrain);
}

void Vegetation::uploadCrabs(const Terrain& terrain) {
    if (meshes_[Crab].empty()) return;
    std::vector<Instance> data;
    data.reserve(crabs_.size());
    for (const CrabAgent& c : crabs_) {
        bool moving = c.state == CrabState::Walk || c.state == CrabState::BackOff;
        float bob  = moving ? std::abs(std::sin(time_ * 22.0f + c.bobPhase)) * 0.012f * c.scale : 0.0f;
        float sink = c.depth * 0.26f * c.scale;              // crab is ~0.2 m tall at scale 1
        // Sit at the mean height of the leg tips so all feet stay planted.
        float groundY = fitGround(terrain, c.pos.x, c.pos.y, c.yaw,
                                  kCrabHalfLen * c.scale, kCrabHalfWid * c.scale).y;
        // Wiggle side to side while digging in / climbing out so it reads as digging.
        float digging = (c.depth > 0.01f && c.depth < 0.99f) ? 1.0f : 0.0f;
        float wiggle  = digging * std::sin(time_ * 38.0f + c.bobPhase) * 0.18f;
        data.push_back({{c.pos.x, groundY + bob - sink, c.pos.y},
                        c.scale, c.yaw + wiggle, c.variation, 1.0f, 0.0f, glm::vec3(1.0f),
                        glm::vec2(c.pitch, c.roll), 0u});
    }
    Mesh& m = meshes_[Crab][0];
    m.instanceCount = static_cast<GLsizei>(data.size());
    glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
    glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(Instance),
                 data.empty() ? nullptr : data.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

// ---------------------------------------------------------------- deer

bool Vegetation::hitsObstacle(glm::vec2 q, float r) const {
    bool hit = false;
    colliders_.query(q.x, q.y, r, [&](const Collider& c) {
        float dx = q.x - c.x, dz = q.y - c.z, rr = r + c.radius;
        if (dx * dx + dz * dz < rr * rr) hit = true;
    });
    return hit;
}

std::vector<glm::vec3> Vegetation::deerPositions() const {
    std::vector<glm::vec3> out;
    out.reserve(deer_.size());
    for (const DeerAgent& d : deer_) out.push_back({d.pos.x, 0.0f, d.pos.y});
    return out;
}

// Dry, gentle mainland ground (no islands, beaches or steep slopes).
bool Vegetation::deerCanStand(const Terrain& terrain, glm::vec2 q) const {
    const TerrainParams& tp = terrain.params();
    float lim = tp.size * 0.5f - 3.0f;
    if (std::abs(q.x) > lim || std::abs(q.y) > lim) return false;
    float h = terrain.heightAt(q.x, q.y) / tp.heightScale;
    if (h < tp.waterLevel + kSandTop || terrain.isIsland(q.x, q.y)) return false;
    return terrain.normalAt(q.x, q.y).y > 0.82f;
}

void Vegetation::updateDeer(float dt, const Terrain& terrain, glm::vec2 pp, glm::vec2 playerVel) {
    if (deer_.empty()) return;
    auto rnd = [this]() {
        deerRng_ = deerRng_ * 1664525u + 1013904223u;
        return static_cast<float>(deerRng_ >> 8) * (1.0f / 16777216.0f);
    };
    auto range = [&](float a, float b) { return a + (b - a) * rnd(); };
    auto wrapPi = [](float a) {
        while (a >  kPi) a -= 2.0f * kPi;
        while (a < -kPi) a += 2.0f * kPi;
        return a;
    };
    // Shader yaw convention: local +x faces (cos, -sin).
    auto yawOf = [](glm::vec2 d) { return std::atan2(-d.y, d.x); };
    auto fwdOf = [](float yaw) { return glm::vec2(std::cos(yaw), -std::sin(yaw)); };

    // This is a shader demo: deer should be easy to look at. They react late, only
    // glance at the player (mostly side-on), get used to them, and only bolt when
    // walked right into or sprinted at - and then not far.
    const float kNoticeDist  = 14.0f; // may stop and look up at the player
    const float kStartleDist = 2.5f;  // walked right into: bolt
    const float kRushDist    = 8.0f;  // sprinting toward them inside this -> bolt
    const float kRushSpeed   = 7.0f;  // m/s of approach that counts as rushing (sprint is ~11)
    const float kSafeDist    = 15.0f; // stop fleeing once this far away

    // Herds: drift toward a wander target; pick a new one now and then.
    for (Herd& h : herds_) {
        h.timer -= dt;
        h.rush = std::max(0.0f, h.rush - dt);
        if (h.timer <= 0.0f && h.rush <= 0.0f) {
            float a = range(0.0f, 2.0f * kPi), r = range(8.0f, 25.0f);
            glm::vec2 t = h.center + glm::vec2(std::cos(a), std::sin(a)) * r;
            if (deerCanStand(terrain, t)) h.target = t;
            h.timer = range(15.0f, 35.0f);
        }
        glm::vec2 d = h.target - h.center;
        float len = glm::length(d);
        float spd = h.rush > 0.0f ? 7.0f : 0.5f;
        if (len > 0.01f) h.center += d / len * std::min(len, spd * dt);
    }

    for (DeerAgent& d : deer_) {
        Herd& h = herds_[d.herd];
        float playerDist = glm::length(d.pos - pp);

        // Spooked (walked right up to, or sprinted at): the whole herd runs away.
        // Otherwise a nearby player is only watched, so deer can be looked at.
        glm::vec2 toDeer = playerDist > 1e-3f ? (d.pos - pp) / playerDist : glm::vec2(1.0f, 0.0f);
        float approach = glm::dot(playerVel, toDeer);
        bool spooked = playerDist < kStartleDist || (playerDist < kRushDist && approach > kRushSpeed);
        if (spooked && d.state != DeerState::Flee) {
            glm::vec2 away = glm::normalize(d.pos - pp + glm::vec2(1e-3f));
            glm::vec2 t = h.center + away * 15.0f;
            if (deerCanStand(terrain, t)) h.target = t;
            h.rush = 2.0f;
            for (DeerAgent& o : deer_)   // most of the herd follows, a few stay put
                if (o.herd == d.herd && (&o == &d || rnd() < 0.7f)) {
                    o.state = DeerState::Flee;
                    o.timer = range(1.5f, 3.0f);
                }
        }

        // Noticing: a random delay, then a short look (head up, turned roughly
        // side-on toward the player, never tracking them), then back to grazing.
        d.calmTimer -= dt;
        bool idle = d.state == DeerState::Graze || d.state == DeerState::Stand;
        if (playerDist < kNoticeDist && idle && d.calmTimer <= 0.0f) {
            if (d.noticeTimer < 0.0f) d.noticeTimer = range(1.5f, 4.0f);
            d.noticeTimer -= dt;
            if (d.noticeTimer <= 0.0f) {
                d.state = DeerState::Watch;
                d.timer = range(2.5f, 5.0f);
                float side = rnd() < 0.5f ? -1.0f : 1.0f;
                d.targetYaw = yawOf(pp - d.pos) + side * range(0.8f, 1.5f);
                d.noticeTimer = -1.0f;
            }
        } else if (playerDist > kNoticeDist + 4.0f) {
            d.noticeTimer = -1.0f;
        }

        glm::vec2 home = h.center + d.offset;
        glm::vec2 toHome = home - d.pos;
        float homeDist = glm::length(toHome);

        float wantSpeed = 0.0f;
        switch (d.state) {
        case DeerState::Flee:
            d.timer -= dt;
            d.targetYaw = playerDist < kSafeDist ? yawOf(d.pos - pp) : yawOf(toHome);
            wantSpeed = 7.0f;
            if (d.timer <= 0.0f && playerDist > kSafeDist) { d.state = DeerState::Stand; d.timer = range(2.0f, 4.0f); }
            break;
        case DeerState::Watch:
            d.timer -= dt;
            if (d.timer <= 0.0f) {
                d.state = rnd() < 0.7f ? DeerState::Graze : DeerState::Stand;
                d.timer = range(4.0f, 10.0f);
                d.calmTimer = range(10.0f, 25.0f);                 // used to the player for a while
            }
            break;
        case DeerState::Walk:
            d.targetYaw = yawOf(toHome);
            wantSpeed = homeDist > 6.0f ? 2.2f : 1.1f;
            if (homeDist < 0.8f) { d.state = DeerState::Graze; d.timer = range(6.0f, 14.0f); }
            break;
        case DeerState::Graze:
        case DeerState::Stand:
            d.timer -= dt;
            if (homeDist > 3.5f) { d.state = DeerState::Walk; break; }
            if (d.timer <= 0.0f) {
                bool graze = d.state == DeerState::Stand;
                d.state = graze ? DeerState::Graze : DeerState::Stand;
                d.timer = graze ? range(6.0f, 14.0f) : range(2.0f, 5.0f);
                d.targetYaw = d.yaw + range(-1.5f, 1.5f);          // wander to a new heading
            }
            if (d.state == DeerState::Graze) {
                // Head comes up for a quick look every few seconds.
                d.liftTimer -= dt;
                if (d.liftTimer < -1.2f) d.liftTimer = range(3.0f, 8.0f);
            }
            break;
        }

        // Turn toward the target heading, then move forward (slower while turning).
        float turnRate = d.state == DeerState::Flee ? 5.0f : 2.0f;
        float diff = wrapPi(d.targetYaw - d.yaw);
        d.yaw += std::clamp(diff, -turnRate * dt, turnRate * dt);
        float align = std::max(0.0f, std::cos(diff));
        d.speed += (wantSpeed * align - d.speed) * std::min(1.0f, dt * 3.0f);
        if (d.speed > 0.01f) {
            glm::vec2 next = d.pos + fwdOf(d.yaw) * d.speed * dt;
            glm::vec2 chest = next + fwdOf(d.yaw) * 0.42f * d.scale;
            if (deerCanStand(terrain, next) && !hitsObstacle(next, 0.25f * d.scale)
                && !hitsObstacle(chest, 0.22f * d.scale)) {
                d.pos = next;
            } else {
                d.speed = 0.0f;
                d.targetYaw = d.yaw + kPi * 0.6f;                  // blocked: turn away
                if (d.state != DeerState::Flee) {
                    h.target = h.center;                           // herd stops here
                    d.offset = d.pos - h.center;                   // and this spot becomes home
                    d.state = DeerState::Stand;
                    d.timer = range(1.0f, 3.0f);
                }
            }
        }
        // Legs cycle with distance covered (a stride is ~1.3 m at scale 1).
        d.gait += d.speed * dt * (2.0f * kPi / (1.3f * d.scale));

        // Neck / head pose for the state.
        float neckT = 0.1f, headT = 0.0f;
        if (d.state == DeerState::Graze && d.liftTimer > 0.0f) {
            neckT = -2.0f;
            headT = 0.6f + 0.08f * std::sin(time_ * 7.0f + d.phase);   // chewing nibble
        } else if (d.state == DeerState::Walk) {
            neckT = -0.3f;
        } else if (d.state == DeerState::Flee) {
            neckT = -0.1f;
        } else if (d.state == DeerState::Watch) {
            neckT = 0.3f;                                          // alert: head high
        }
        float k = std::min(1.0f, dt * 2.5f);
        d.neck += (neckT - d.neck) * k;
        d.head += (headT - d.head) * k;

        GroundFit g = fitGround(terrain, d.pos.x, d.pos.y, d.yaw, kDeerHipX * d.scale, kDeerHipZ * d.scale);
        d.bodyPitch += (g.pitch - d.bodyPitch) * std::min(1.0f, dt * 6.0f);
    }

    // Keep deer from overlapping. Each deer's footprint is four circles along its
    // spine: rump, middle, chest, and head (further forward while grazing). The
    // deepest-overlapping circle pair of two deer pushes them apart, half each.
    auto footprint = [&](const DeerAgent& d, glm::vec2* c, float* r) {
        glm::vec2 f = fwdOf(d.yaw);
        float s = d.scale;
        c[0] = d.pos - f * 0.42f * s; r[0] = 0.24f * s;
        c[1] = d.pos;                 r[1] = 0.26f * s;
        c[2] = d.pos + f * 0.42f * s; r[2] = 0.24f * s;
        c[3] = d.pos + f * (d.neck < -1.0f ? 0.95f : 0.65f) * s; r[3] = 0.16f * s;
    };
    for (int iter = 0; iter < 2; ++iter) {
        for (size_t i = 0; i < deer_.size(); ++i) {
            for (size_t j = i + 1; j < deer_.size(); ++j) {
                DeerAgent& a = deer_[i];
                DeerAgent& b = deer_[j];
                glm::vec2 dc = a.pos - b.pos;
                float reach = 1.3f * (a.scale + b.scale);
                if (dc.x * dc.x + dc.y * dc.y > reach * reach) continue;
                glm::vec2 ca[4], cb[4];
                float ra[4], rb[4];
                footprint(a, ca, ra);
                footprint(b, cb, rb);
                float best = 0.0f;
                glm::vec2 n(0.0f);
                for (int p = 0; p < 4; ++p)
                    for (int q = 0; q < 4; ++q) {
                        glm::vec2 d = ca[p] - cb[q];
                        float len = glm::length(d);
                        float pen = ra[p] + rb[q] - len;
                        if (pen > best) {
                            best = pen;
                            n = len > 1e-4f ? d / len
                              : (glm::length(dc) > 1e-4f ? glm::normalize(dc) : glm::vec2(1.0f, 0.0f));
                        }
                    }
                if (best <= 0.0f) continue;
                glm::vec2 push = n * (best * 0.5f);
                if (deerCanStand(terrain, a.pos + push) && !hitsObstacle(a.pos + push, 0.25f * a.scale)) a.pos += push;
                if (deerCanStand(terrain, b.pos - push) && !hitsObstacle(b.pos - push, 0.25f * b.scale)) b.pos -= push;
            }
        }
    }

    // Push deer out of trunks and rocks (spawned inside one, or turned into one):
    // each body circle (rump, middle, chest) is moved out along the contact normal.
    for (DeerAgent& d : deer_) {
        glm::vec2 c[4];
        float r[4];
        footprint(d, c, r);
        for (int p = 0; p < 3; ++p) {
            colliders_.query(c[p].x, c[p].y, r[p], [&](const Collider& o) {
                glm::vec2 dv = c[p] - glm::vec2(o.x, o.z);
                float len = glm::length(dv), pen = r[p] + o.radius - len;
                if (pen <= 0.0f) return;
                glm::vec2 n = len > 1e-4f ? dv / len : glm::vec2(1.0f, 0.0f);
                if (deerCanStand(terrain, d.pos + n * pen)) d.pos += n * pen;
            });
        }
    }
    uploadDeer(terrain);
}

void Vegetation::uploadDeer(const Terrain& terrain) {
    if (meshes_[Deer].empty()) return;
    std::array<std::vector<Instance>, kDeerPartCount> parts;
    // Body-space point -> world, matching the vegetation shader (pitch, then yaw, then scale).
    auto pitchRot = [](float a, glm::vec3 v) {
        float c = std::cos(a), s = std::sin(a);
        return glm::vec3(c * v.x - s * v.y, s * v.x + c * v.y, v.z);
    };
    auto yawRot = [](float a, glm::vec3 v) {
        float c = std::cos(a), s = std::sin(a);
        return glm::vec3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
    };
    for (const DeerAgent& d : deer_) {
        float groundY = fitGround(terrain, d.pos.x, d.pos.y, d.yaw,
                                  kDeerHipX * d.scale, kDeerHipZ * d.scale).y;
        float stride = std::min(1.0f, d.speed / 1.5f);                 // 0 standing .. 1 walking+
        float bob = std::abs(std::sin(d.gait)) * 0.03f * stride * d.scale;
        glm::vec3 base(d.pos.x, groundY + bob, d.pos.y);
        float bp = d.bodyPitch;
        auto place = [&](int part, glm::vec3 local, float pitch) {
            glm::vec3 w = base + yawRot(d.yaw, local) * d.scale;
            parts[part].push_back({w, d.scale, d.yaw, d.variation, 1.0f, 0.0f, glm::vec3(1.0f),
                                   glm::vec2(pitch, 0.0f), 0u});
        };

        place(d.type == DeerType::Fawn ? kDeerFawnBody : kDeerBody, glm::vec3(0.0f), bp);

        // Legs stay vertical (the ground under each hip follows the slope); diagonal
        // pairs swing together. Running lengthens the swing.
        float amp = (d.speed > 4.0f ? 0.65f : 0.4f) * stride;
        for (int i = 0; i < 4; ++i) {
            float sx = (i < 2) ? 1.0f : -1.0f, sz = (i % 2 == 0) ? 1.0f : -1.0f;
            float phase = (sx * sz > 0.0f) ? 0.0f : kPi;
            glm::vec3 hip = pitchRot(bp, {kDeerHipX * sx, kDeerHipY, kDeerHipZ * sz});
            place(i < 2 ? kDeerFrontLeg : kDeerHindLeg, hip, amp * std::sin(d.gait + phase));
        }

        glm::vec3 neckBase = pitchRot(bp, kDeerNeckBase);
        place(kDeerNeck, neckBase, bp + d.neck);
        glm::vec3 headPos = neckBase + pitchRot(bp + d.neck, kDeerNeckTop);
        place(d.type == DeerType::Buck ? kDeerHeadBuck : kDeerHeadDoe, headPos, bp + d.neck + d.head);
    }
    for (size_t v = 0; v < parts.size() && v < meshes_[Deer].size(); ++v) {
        Mesh& m = meshes_[Deer][v];
        m.instanceCount = static_cast<GLsizei>(parts[v].size());
        glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
        glBufferData(GL_ARRAY_BUFFER, parts[v].size() * sizeof(Instance),
                     parts[v].empty() ? nullptr : parts[v].data(), GL_DYNAMIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Vegetation::draw(const Shader& shader, float swayStrength) const {
    for (int k = 0; k < KindCount; ++k) {
        shader.set("uObjectId", static_cast<float>(10 + k));   // objid::VegetationBase + kind
        for (const Mesh& m : meshes_[k]) {
            if (m.instanceCount == 0) continue;
            shader.set("uSway", m.sway * swayStrength);
            shader.set("uAoHeight", m.ao);
            glBindVertexArray(m.vao);
            glDrawArraysInstanced(GL_TRIANGLES, 0, m.vertexCount, m.instanceCount);
        }
    }
    glBindVertexArray(0);
}
