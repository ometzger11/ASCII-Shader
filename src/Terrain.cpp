#include "Terrain.h"
#include "Noise.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

Terrain::~Terrain() {
    if (waterVbo_) glDeleteBuffers(1, &waterVbo_);
    if (waterVao_) glDeleteVertexArrays(1, &waterVao_);
    if (ebo_) glDeleteBuffers(1, &ebo_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
}

void Terrain::generate(const TerrainParams& p) {
    params_ = p;
    const int   n    = std::max(2, p.resolution);
    const float step = p.size / static_cast<float>(n - 1);
    const float half = p.size * 0.5f;
    const float waterH = p.waterLevel * p.heightScale;

    PerlinNoise noise(p.seed);

    // 1. Heightmap (raw terrain height, water not yet applied).
    std::vector<float> raw(static_cast<size_t>(n) * n);
    for (int z = 0; z < n; ++z) {
        for (int x = 0; x < n; ++x) {
            float wx = -half + x * step + p.offset.x;
            float wz = -half + z * step + p.offset.y;
            float h = noise.fbm(wx * p.noiseScale, wz * p.noiseScale,
                                p.octaves, p.persistence, p.lacunarity);
            // Redistribute: map to [0,1], apply power, back to [-1,1].
            float t = std::clamp(h * 0.5f + 0.5f, 0.0f, 1.0f);
            t = std::pow(t, p.redistribution);
            raw[static_cast<size_t>(z) * n + x] = (t * 2.0f - 1.0f) * p.heightScale;
        }
    }

    auto rawAt = [&](int x, int z) {
        x = std::clamp(x, 0, n - 1);
        z = std::clamp(z, 0, n - 1);
        return raw[static_cast<size_t>(z) * n + x];
    };

    // 2. Vertices keep the real seabed shape; the water is a separate flat plane, so
    //    the shoreline is the smooth intersection of the mesh with that plane.
    //    heights_ (used for walking/placement) treats water as a flat surface.
    heights_.assign(raw.size(), 0.0f);
    std::vector<Vertex> verts(raw.size());
    for (int z = 0; z < n; ++z) {
        for (int x = 0; x < n; ++x) {
            size_t i = static_cast<size_t>(z) * n + x;
            float h = raw[i];
            heights_[i] = std::max(h, waterH);

            float hl = rawAt(x - 1, z), hr = rawAt(x + 1, z);
            float hd = rawAt(x, z - 1), hu = rawAt(x, z + 1);
            glm::vec3 normal = glm::normalize(glm::vec3(hl - hr, 2.0f * step, hd - hu));
            verts[i] = { {-half + x * step, h, -half + z * step}, normal };
        }
    }

    // Water plane covering the whole patch.
    const float wv[] = {-half, waterH, -half,   half, waterH, -half,   half, waterH,  half,
                        -half, waterH, -half,   half, waterH,  half,  -half, waterH,  half};
    if (!waterVao_) {
        glGenVertexArrays(1, &waterVao_);
        glGenBuffers(1, &waterVbo_);
    }
    glBindVertexArray(waterVao_);
    glBindBuffer(GL_ARRAY_BUFFER, waterVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(wv), wv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glBindVertexArray(0);

    // 3. Indices: two triangles per grid quad (CCW seen from above).
    std::vector<uint32_t> idx;
    idx.reserve(static_cast<size_t>(n - 1) * (n - 1) * 6);
    for (int z = 0; z < n - 1; ++z) {
        for (int x = 0; x < n - 1; ++x) {
            uint32_t a = z * n + x, b = a + 1, c = a + n, d = c + 1;
            idx.insert(idx.end(), {a, c, b, b, c, d});
        }
    }

    upload(verts, idx);
}

void Terrain::upload(const std::vector<Vertex>& verts, const std::vector<uint32_t>& idx) {
    if (!vao_) {
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glGenBuffers(1, &ebo_);
    }
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(Vertex), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(uint32_t), idx.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, normal));
    glBindVertexArray(0);

    indexCount_ = static_cast<GLsizei>(idx.size());
}

void Terrain::draw() const {
    if (!vao_) return;
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void Terrain::drawWater() const {
    if (!waterVao_) return;
    glBindVertexArray(waterVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

float Terrain::heightAt(float x, float z) const {
    const int n = std::max(2, params_.resolution);
    if (heights_.size() != static_cast<size_t>(n) * n) return 0.0f;
    const float half = params_.size * 0.5f;
    const float step = params_.size / static_cast<float>(n - 1);

    float gx = std::clamp((x + half) / step, 0.0f, static_cast<float>(n - 1));
    float gz = std::clamp((z + half) / step, 0.0f, static_cast<float>(n - 1));
    int x0 = std::min(static_cast<int>(gx), n - 2);
    int z0 = std::min(static_cast<int>(gz), n - 2);
    float tx = gx - x0, tz = gz - z0;

    auto H = [&](int xi, int zi) { return heights_[static_cast<size_t>(zi) * n + xi]; };
    float h0 = H(x0, z0)     + (H(x0 + 1, z0)     - H(x0, z0))     * tx;
    float h1 = H(x0, z0 + 1) + (H(x0 + 1, z0 + 1) - H(x0, z0 + 1)) * tx;
    return h0 + (h1 - h0) * tz;
}

glm::vec3 Terrain::normalAt(float x, float z) const {
    const int n = std::max(2, params_.resolution);
    const float e = params_.size / static_cast<float>(n - 1);
    float hl = heightAt(x - e, z), hr = heightAt(x + e, z);
    float hd = heightAt(x, z - e), hu = heightAt(x, z + e);
    return glm::normalize(glm::vec3(hl - hr, 2.0f * e, hd - hu));
}
