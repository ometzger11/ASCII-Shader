#include "Terrain.h"
#include "Noise.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

Terrain::~Terrain() {
    if (heightTex_) glDeleteTextures(1, &heightTex_);
    if (waterEbo_) glDeleteBuffers(1, &waterEbo_);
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

    // 2. Islands, plus a soft per-vertex island weight for the shader: the mask is
    //    grown a few cells into the surrounding water so the shoreline has no seam.
    detectIslands(raw, n, step, waterH);
    std::vector<float> islandW(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) islandW[i] = islandMask_[i] ? 1.0f : 0.0f;
    for (int pass = 0; pass < 3; ++pass) {
        std::vector<float> grown = islandW;
        for (int z = 0; z < n; ++z)
            for (int x = 0; x < n; ++x) {
                size_t i = static_cast<size_t>(z) * n + x;
                if (raw[i] > waterH) continue;              // only grow over water
                float m = islandW[i];
                if (x > 0)     m = std::max(m, islandW[i - 1]);
                if (x < n - 1) m = std::max(m, islandW[i + 1]);
                if (z > 0)     m = std::max(m, islandW[i - n]);
                if (z < n - 1) m = std::max(m, islandW[i + n]);
                grown[i] = m;
            }
        islandW.swap(grown);
    }

    // 3. Vertices keep the real seabed shape; the water is a separate surface, so
    //    the shoreline is the smooth intersection of the mesh with it.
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
            verts[i] = { {-half + x * step, h, -half + z * step}, normal, islandW[i] };
        }
    }

    // 4. Indices: two triangles per grid quad (CCW seen from above).
    std::vector<uint32_t> idx;
    idx.reserve(static_cast<size_t>(n - 1) * (n - 1) * 6);
    for (int z = 0; z < n - 1; ++z) {
        for (int x = 0; x < n - 1; ++x) {
            uint32_t a = z * n + x, b = a + 1, c = a + n, d = c + 1;
            idx.insert(idx.end(), {a, c, b, b, c, d});
        }
    }

    upload(verts, idx);
    buildWater(half, waterH);

    // Heightmap texture (texel (x, z) = grid vertex (x, z)), sampled by the water shader.
    if (!heightTex_) glGenTextures(1, &heightTex_);
    glBindTexture(GL_TEXTURE_2D, heightTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, n, n, 0, GL_RED, GL_FLOAT, raw.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Terrain::bindHeightTexture(int unit) const {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, heightTex_);
}

// Label connected land regions (4-neighbour flood fill). A region is an island if
// it's between 25 m² and islandMaxArea and doesn't touch the map edge (edge land
// may continue off-map, so its size is unknown).
void Terrain::detectIslands(const std::vector<float>& raw, int n, float step, float waterH) {
    const size_t total = static_cast<size_t>(n) * n;
    islandMask_.assign(total, 0);
    islandCount_ = 0;

    const float landH = waterH + 0.01f;
    std::vector<uint8_t> seen(total, 0);
    std::vector<int> stack, region;
    const float cellArea = step * step;
    for (size_t start = 0; start < total; ++start) {
        if (raw[start] <= landH || seen[start]) continue;
        region.clear();
        stack.assign(1, static_cast<int>(start));
        seen[start] = 1;
        bool touchesEdge = false;
        while (!stack.empty()) {
            int i = stack.back();
            stack.pop_back();
            region.push_back(i);
            int x = i % n, z = i / n;
            if (x == 0 || z == 0 || x == n - 1 || z == n - 1) touchesEdge = true;
            const int nb[4][2] = {{x - 1, z}, {x + 1, z}, {x, z - 1}, {x, z + 1}};
            for (const auto& q : nb) {
                if (q[0] < 0 || q[1] < 0 || q[0] >= n || q[1] >= n) continue;
                size_t j = static_cast<size_t>(q[1]) * n + q[0];
                if (raw[j] > landH && !seen[j]) { seen[j] = 1; stack.push_back(static_cast<int>(j)); }
            }
        }
        float area = region.size() * cellArea;
        if (!touchesEdge && area <= params_.islandMaxArea && area >= 25.0f) {  // ignore sandbars
            for (int i : region) islandMask_[i] = 1;
            ++islandCount_;
        }
    }
}

bool Terrain::isIsland(float x, float z) const {
    const int n = std::max(2, params_.resolution);
    if (islandCount_ == 0 || islandMask_.size() != static_cast<size_t>(n) * n) return false;
    const float half = params_.size * 0.5f;
    const float step = params_.size / static_cast<float>(n - 1);
    int ix = std::clamp(static_cast<int>(std::lround((x + half) / step)), 0, n - 1);
    int iz = std::clamp(static_cast<int>(std::lround((z + half) / step)), 0, n - 1);
    return islandMask_[static_cast<size_t>(iz) * n + ix] != 0;
}

// Water surface: a grid (not one quad) so the vertex shader can move it in waves.
void Terrain::buildWater(float half, float waterH) {
    const int g = 160;                                  // quads per side
    const float s = 2.0f * half / g;
    std::vector<float> wv;
    wv.reserve(static_cast<size_t>(g + 1) * (g + 1) * 3);
    for (int z = 0; z <= g; ++z)
        for (int x = 0; x <= g; ++x)
            wv.insert(wv.end(), {-half + x * s, waterH, -half + z * s});
    std::vector<uint32_t> wi;
    wi.reserve(static_cast<size_t>(g) * g * 6);
    for (int z = 0; z < g; ++z)
        for (int x = 0; x < g; ++x) {
            uint32_t a = z * (g + 1) + x, b = a + 1, c = a + g + 1, d = c + 1;
            wi.insert(wi.end(), {a, c, b, b, c, d});
        }

    if (!waterVao_) {
        glGenVertexArrays(1, &waterVao_);
        glGenBuffers(1, &waterVbo_);
        glGenBuffers(1, &waterEbo_);
    }
    glBindVertexArray(waterVao_);
    glBindBuffer(GL_ARRAY_BUFFER, waterVbo_);
    glBufferData(GL_ARRAY_BUFFER, wv.size() * sizeof(float), wv.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, waterEbo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, wi.size() * sizeof(uint32_t), wi.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    glBindVertexArray(0);
    waterIndexCount_ = static_cast<GLsizei>(wi.size());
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
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, island));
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
    glDrawElements(GL_TRIANGLES, waterIndexCount_, GL_UNSIGNED_INT, nullptr);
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
