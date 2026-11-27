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

constexpr float kPi = 3.14159265f;

// ---------------------------------------------------------------- helpers

// Platform-independent uniform floats (std::uniform_real_distribution is not).
struct Rng {
    std::mt19937 m;
    explicit Rng(uint32_t seed) : m(seed) {}
    float next() { return static_cast<float>(m() >> 8) * (1.0f / 16777216.0f); }
    float range(float a, float b) { return a + (b - a) * next(); }
};

float smoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Flat-shaded triangle; normal flipped to point away from `center`.
void tri(Verts& v, glm::vec3 a, glm::vec3 b, glm::vec3 c,
         glm::vec3 color, glm::vec3 center, float tintW = 0.0f) {
    glm::vec3 n = glm::normalize(glm::cross(b - a, c - a));
    if (glm::dot(n, (a + b + c) / 3.0f - center) < 0.0f) n = -n;
    v.push_back({a, n, color, tintW});
    v.push_back({b, n, color, tintW});
    v.push_back({c, n, color, tintW});
}

// Frustum / cone along +Y (rTop = 0 makes a cone). Includes top cap if rTop > 0.
void frustum(Verts& v, float rBot, float rTop, float y0, float y1, int seg,
             glm::vec3 color, float tintW = 0.0f) {
    glm::vec3 center(0.0f, (y0 + y1) * 0.5f, 0.0f);
    for (int i = 0; i < seg; ++i) {
        float a0 = 2.0f * kPi * i / seg, a1 = 2.0f * kPi * (i + 1) / seg;
        glm::vec3 b0(std::cos(a0) * rBot, y0, std::sin(a0) * rBot);
        glm::vec3 b1(std::cos(a1) * rBot, y0, std::sin(a1) * rBot);
        glm::vec3 t0(std::cos(a0) * rTop, y1, std::sin(a0) * rTop);
        glm::vec3 t1(std::cos(a1) * rTop, y1, std::sin(a1) * rTop);
        if (rTop > 0.0f) {
            tri(v, b0, b1, t1, color, center, tintW);
            tri(v, b0, t1, t0, color, center, tintW);
            tri(v, t0, t1, glm::vec3(0, y1, 0), color, glm::vec3(0, y0, 0), tintW);
        } else {
            tri(v, b0, b1, glm::vec3(0, y1, 0), color, center, tintW);
        }
        // underside, so cones seen from below aren't hollow
        tri(v, b1, b0, glm::vec3(0, y0, 0), color, glm::vec3(0, y1, 0), tintW);
    }
}

// Deterministic per-position hash in [0,1) for vertex jitter.
float hash3(glm::vec3 p) {
    float s = std::sin(glm::dot(p, glm::vec3(12.9898f, 78.233f, 37.719f))) * 43758.5453f;
    return s - std::floor(s);
}

// Lumpy ellipsoid from a once-subdivided icosahedron.
void blob(Verts& v, glm::vec3 center, glm::vec3 radii, float jitter,
          glm::vec3 color, float tintW = 0.0f) {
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
        float r = 1.0f + jitter * (hash3(unit) * 2.0f - 1.0f);
        return center + unit * r * radii;
    };
    for (const auto& f : faces) {
        glm::vec3 a = base[f[0]], b = base[f[1]], c = base[f[2]];
        glm::vec3 ab = glm::normalize(a + b), bc = glm::normalize(b + c), ca = glm::normalize(c + a);
        glm::vec3 pa = place(a), pb = place(b), pc = place(c);
        glm::vec3 pab = place(ab), pbc = place(bc), pca = place(ca);
        tri(v, pa, pab, pca, color, center, tintW);
        tri(v, pb, pbc, pab, color, center, tintW);
        tri(v, pc, pca, pbc, color, center, tintW);
        tri(v, pab, pbc, pca, color, center, tintW);
    }
}

// ---------------------------------------------------------------- meshes
// All meshes are ~1 unit tall (rocks/bushes smaller); instances scale them.

const glm::vec3 kBark(0.33f, 0.23f, 0.15f);

Verts makePine() {
    Verts v;
    const glm::vec3 needles(0.11f, 0.28f, 0.15f);
    frustum(v, 0.06f, 0.04f, 0.0f, 0.30f, 6, kBark);
    frustum(v, 0.42f, 0.0f, 0.18f, 0.62f, 8, needles);
    frustum(v, 0.33f, 0.0f, 0.42f, 0.86f, 8, needles * 1.08f);
    frustum(v, 0.22f, 0.0f, 0.66f, 1.06f, 8, needles * 1.16f);
    return v;
}

Verts makeBroadleaf() {
    Verts v;
    const glm::vec3 leaves(0.22f, 0.42f, 0.16f);
    frustum(v, 0.07f, 0.045f, 0.0f, 0.55f, 6, kBark);
    blob(v, {0.0f, 0.72f, 0.0f},   {0.38f, 0.30f, 0.38f}, 0.12f, leaves);
    blob(v, {0.18f, 0.60f, 0.08f}, {0.24f, 0.20f, 0.24f}, 0.15f, leaves * 0.92f);
    blob(v, {-0.15f, 0.62f, -0.12f}, {0.25f, 0.21f, 0.25f}, 0.15f, leaves * 1.06f);
    return v;
}

Verts makeBush() {
    Verts v;
    const glm::vec3 leaves(0.20f, 0.36f, 0.14f);
    blob(v, {0.0f, 0.22f, 0.0f},  {0.50f, 0.34f, 0.50f}, 0.18f, leaves);
    blob(v, {0.28f, 0.16f, 0.1f}, {0.28f, 0.22f, 0.28f}, 0.18f, leaves * 1.1f);
    return v;
}

Verts makeFlower() {
    Verts v;
    const glm::vec3 stem(0.25f, 0.45f, 0.18f);
    frustum(v, 0.025f, 0.018f, 0.0f, 0.38f, 4, stem);
    blob(v, {0.0f, 0.42f, 0.0f}, {0.12f, 0.05f, 0.12f}, 0.0f, glm::vec3(1.0f), 1.0f); // petals
    blob(v, {0.0f, 0.45f, 0.0f}, {0.04f, 0.03f, 0.04f}, 0.0f, glm::vec3(0.95f, 0.8f, 0.2f)); // center
    return v;
}

Verts makeGrass() {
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
        v.push_back({base - side * 0.035f, up, col * 0.75f, 0.0f});
        v.push_back({base + side * 0.035f, up, col * 0.75f, 0.0f});
        v.push_back({tip, up, col * 1.15f, 0.0f});
    }
    return v;
}

Verts makeRock() {
    Verts v;
    blob(v, {0.0f, 0.12f, 0.0f}, {0.60f, 0.40f, 0.50f}, 0.28f, glm::vec3(0.47f, 0.45f, 0.43f));
    return v;
}

} // namespace

// ---------------------------------------------------------------- class

const char* Vegetation::kindName(Kind k) {
    static const char* names[KindCount] = {"Pines", "Broadleaf", "Bushes", "Flowers", "Grass", "Rocks"};
    return names[k];
}

Vegetation::~Vegetation() {
    for (auto& m : meshes_) {
        if (m.instVbo) glDeleteBuffers(1, &m.instVbo);
        if (m.vbo) glDeleteBuffers(1, &m.vbo);
        if (m.vao) glDeleteVertexArrays(1, &m.vao);
    }
}

void Vegetation::buildMeshes() {
    const Verts sources[KindCount] = {makePine(), makeBroadleaf(), makeBush(),
                                      makeFlower(), makeGrass(), makeRock()};
    const float sway[KindCount] = {0.015f, 0.02f, 0.02f, 0.06f, 0.08f, 0.0f};

    for (int k = 0; k < KindCount; ++k) {
        Mesh& m = meshes_[k];
        m.sway = sway[k];
        m.vertexCount = static_cast<GLsizei>(sources[k].size());

        glGenVertexArrays(1, &m.vao);
        glGenBuffers(1, &m.vbo);
        glGenBuffers(1, &m.instVbo);
        glBindVertexArray(m.vao);

        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, sources[k].size() * sizeof(Vertex), sources[k].data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, color));
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, tintWeight));

        glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
        glEnableVertexAttribArray(4); // pos + scale
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, pos));
        glEnableVertexAttribArray(5); // rotation + variation
        glVertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, rotation));
        glEnableVertexAttribArray(6); // tint
        glVertexAttribPointer(6, 3, GL_FLOAT, GL_FALSE, sizeof(Instance), (void*)offsetof(Instance, tint));
        glVertexAttribDivisor(4, 1);
        glVertexAttribDivisor(5, 1);
        glVertexAttribDivisor(6, 1);
        glBindVertexArray(0);
    }
    built_ = true;
}

void Vegetation::generate(const Terrain& terrain, const VegetationParams& p) {
    if (!built_) buildMeshes();

    std::array<std::vector<Instance>, KindCount> inst;

    if (p.enabled) {
        const TerrainParams& tp = terrain.params();
        const float half   = tp.size * 0.5f;
        const float hs     = tp.heightScale;
        const float waterN = tp.waterLevel;          // normalized water level
        const uint32_t seed = tp.seed;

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
                    float y = terrain.heightAt(x, z);
                    float h = y / hs;
                    if (h <= waterN + 0.01f) continue;           // never in water
                    glm::vec3 n = terrain.normalAt(x, z);
                    Instance in{{x, y, z}, 1.0f, rng.range(0.0f, 2.0f * kPi),
                                rng.range(0.85f, 1.15f), glm::vec3(1.0f)};
                    if (fn(in, h, n.y, roll, rng)) inst[kind].push_back(in);
                }
            }
        };

        // Grass band: above the beach, below the rock line.
        auto lowland = [&](float h) {
            return smoothstep(waterN + 0.03f, waterN + 0.07f, h) * (1.0f - smoothstep(0.35f, 0.5f, h));
        };

        // Trees
        scatter(Pine, 3.2f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.82f) return false;
            float fm = forestMask(in.pos.x, in.pos.z);
            float pineW  = smoothstep(0.02f, 0.2f, h) * (1.0f - smoothstep(0.5f, 0.62f, h));
            float broadW = lowland(h) * (1.0f - smoothstep(0.12f, 0.28f, h));
            float habitat = std::max(pineW, broadW);
            float prob = (0.45f * p.forestDensity * fm + 0.03f * p.openTreeDensity * (1.0f - fm)) * habitat;
            if (roll >= prob) return false;
            bool pine = rng.next() * (pineW + broadW) < pineW;
            in.scale = pine ? rng.range(6.0f, 12.0f) : rng.range(5.0f, 9.0f);
            in.pos.y -= 0.3f;
            if (!pine) inst[Broadleaf].push_back(in);
            return pine;
        });

        // Bushes: mostly along forest edges
        scatter(Bush, 4.0f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.8f) return false;
            float fm = forestMask(in.pos.x, in.pos.z);
            float edge = fm * (1.0f - fm) * 4.0f;
            float prob = (0.35f * edge + 0.04f) * p.bushDensity * lowland(h);
            if (roll >= prob) return false;
            in.scale = rng.range(1.2f, 2.6f);
            in.pos.y -= 0.15f;
            return true;
        });

        // Flowers: meadow patches, one dominant color per patch
        const glm::vec3 palette[] = {
            {0.95f, 0.95f, 0.92f}, {0.98f, 0.85f, 0.20f}, {0.62f, 0.38f, 0.85f},
            {0.92f, 0.32f, 0.42f}, {0.38f, 0.52f, 0.95f}, {0.98f, 0.55f, 0.18f}};
        const int paletteN = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
        scatter(Flower, 1.1f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.88f) return false;
            float wx = in.pos.x + tp.offset.x, wz = in.pos.z + tp.offset.y;
            float meadow = (1.0f - forestMask(in.pos.x, in.pos.z)) * lowland(h)
                           * (1.0f - smoothstep(0.2f, 0.3f, h));
            float patch = patchNoise.fbm(wx * 0.04f, wz * 0.04f, 2, 0.5f, 2.0f) * 0.5f + 0.5f;
            float prob = 0.7f * p.flowerDensity * meadow * smoothstep(0.55f, 0.72f, patch);
            if (roll >= prob) return false;
            float c = colorNoise.noise(wx * 0.02f, wz * 0.02f) * 0.5f + 0.5f;
            int idx = std::clamp(static_cast<int>(c * paletteN), 0, paletteN - 1);
            if (rng.next() < 0.12f) idx = static_cast<int>(rng.next() * paletteN) % paletteN;
            in.tint = palette[idx];
            in.scale = rng.range(0.6f, 1.0f);
            return true;
        });

        // Grass tufts
        scatter(Grass, 0.9f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            if (ny < 0.75f) return false;
            float prob = 0.55f * p.grassDensity * lowland(h);
            if (roll >= prob) return false;
            in.scale = rng.range(0.6f, 1.3f);
            in.variation = rng.range(0.75f, 1.2f);
            return true;
        });

        // Rocks: steep slopes, high ground, scattered boulders
        scatter(Rock, 6.0f, [&](Instance& in, float h, float ny, float roll, Rng& rng) {
            float slope = 1.0f - ny;
            float prob = (0.03f + 0.35f * smoothstep(0.15f, 0.45f, slope)
                          + 0.12f * smoothstep(0.35f, 0.6f, h)) * p.rockDensity;
            if (roll >= prob) return false;
            in.scale = rng.range(0.8f, 3.5f);
            in.variation = rng.range(0.8f, 1.15f);
            return true;
        });
    }

    treePositions_.clear();
    for (int k : {Pine, Broadleaf})
        for (const Instance& in : inst[k]) treePositions_.push_back(in.pos);

    // Collision shapes sized from the meshes above (trunk radius ~0.06-0.07 of scale,
    // rock ~0.5 wide and ~0.5 tall of scale), slightly generous so you don't clip leaves.
    std::vector<Collider> cols;
    for (const Instance& in : inst[Pine])
        cols.push_back({in.pos.x, in.pos.z, 0.075f * in.scale, in.pos.y + in.scale});
    for (const Instance& in : inst[Broadleaf])
        cols.push_back({in.pos.x, in.pos.z, 0.085f * in.scale, in.pos.y + in.scale});
    for (const Instance& in : inst[Rock])
        cols.push_back({in.pos.x, in.pos.z, 0.5f * in.scale, in.pos.y + 0.45f * in.scale});
    colliders_.build(std::move(cols), terrain.params().size);

    for (int k = 0; k < KindCount; ++k) {
        Mesh& m = meshes_[k];
        m.instanceCount = static_cast<GLsizei>(inst[k].size());
        glBindBuffer(GL_ARRAY_BUFFER, m.instVbo);
        glBufferData(GL_ARRAY_BUFFER, inst[k].size() * sizeof(Instance),
                     inst[k].empty() ? nullptr : inst[k].data(), GL_STATIC_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Vegetation::draw(const Shader& shader, float swayStrength) const {
    for (const Mesh& m : meshes_) {
        if (m.instanceCount == 0) continue;
        shader.set("uSway", m.sway * swayStrength);
        glBindVertexArray(m.vao);
        glDrawArraysInstanced(GL_TRIANGLES, 0, m.vertexCount, m.instanceCount);
    }
    glBindVertexArray(0);
}
