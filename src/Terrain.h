#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

struct TerrainParams {
    uint32_t seed        = 3296934412u;
    int   resolution     = 256;    // vertices per side
    float size           = 720.0f; // world units per side
    float heightScale    = 60.0f;  // max height above/below 0
    float noiseScale     = 0.008f; // base frequency (per world unit)
    int   octaves        = 5;
    float persistence    = 0.5f;   // amplitude falloff per octave
    float lacunarity     = 2.0f;   // frequency growth per octave
    float redistribution = 1.3f;   // >1 flattens valleys, sharpens peaks
    float waterLevel     = -0.165f; // fraction of heightScale; below = flat water
    glm::vec2 offset     {0.0f};   // pan through the noise field
    // Landmasses smaller than this (m²) that don't touch the map edge are islands:
    // sandier ground and a tropical biome.
    float islandMaxArea  = 6000.0f;
};

class Terrain {
public:
    Terrain() = default;
    ~Terrain();
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    void generate(const TerrainParams& p);
    void draw() const;      // land + seabed
    void drawWater() const; // water surface grid (draw after opaque geometry, blended)
    // Raw ground height (seabed included) as an R32F texture, for water depth effects.
    void bindHeightTexture(int unit) const;

    // Height at world (x, z), bilinear on the grid; water counts as a flat surface.
    float heightAt(float x, float z) const;
    // Surface normal at world (x, z), from finite differences of heightAt.
    glm::vec3 normalAt(float x, float z) const;
    float waterHeight() const { return params_.waterLevel * params_.heightScale; }

    // Island lookup (nearest grid point) and count of detected islands.
    bool isIsland(float x, float z) const;
    int  islandCount() const { return islandCount_; }

    const TerrainParams& params() const { return params_; }
    size_t triangleCount() const { return indexCount_ / 3; }

private:
    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        float     island; // 1 on (and just around) islands; shader widens the sand band
    };

    void detectIslands(const std::vector<float>& raw, int n, float step, float waterH);
    void buildWater(float half, float waterH);
    void upload(const std::vector<Vertex>& verts, const std::vector<uint32_t>& idx);

    TerrainParams        params_;
    std::vector<float>   heights_;    // resolution^2, row-major (z rows, x cols)
    std::vector<uint8_t> islandMask_; // same grid; 1 = island land
    int islandCount_ = 0;
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0;
    GLuint waterVao_ = 0, waterVbo_ = 0, waterEbo_ = 0;
    GLuint heightTex_ = 0;
    GLsizei indexCount_ = 0, waterIndexCount_ = 0;
};
