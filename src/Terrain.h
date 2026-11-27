#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

struct TerrainParams {
    uint32_t seed        = 1337;
    int   resolution     = 256;    // vertices per side
    float size           = 200.0f; // world units per side
    float heightScale    = 40.0f;  // max height above/below 0
    float noiseScale     = 0.008f; // base frequency (per world unit)
    int   octaves        = 6;
    float persistence    = 0.5f;   // amplitude falloff per octave
    float lacunarity     = 2.0f;   // frequency growth per octave
    float redistribution = 1.6f;   // >1 flattens valleys, sharpens peaks
    float waterLevel     = -0.15f; // fraction of heightScale; below = flat water
    glm::vec2 offset     {0.0f};   // pan through the noise field
};

class Terrain {
public:
    Terrain() = default;
    ~Terrain();
    Terrain(const Terrain&) = delete;
    Terrain& operator=(const Terrain&) = delete;

    void generate(const TerrainParams& p);
    void draw() const;      // land + seabed
    void drawWater() const; // flat water plane (draw after opaque geometry, blended)

    // Height at world (x, z), bilinear on the grid. Useful later for collision.
    float heightAt(float x, float z) const;
    // Surface normal at world (x, z), from finite differences of heightAt.
    glm::vec3 normalAt(float x, float z) const;
    float waterHeight() const { return params_.waterLevel * params_.heightScale; }

    const TerrainParams& params() const { return params_; }
    size_t triangleCount() const { return indexCount_ / 3; }

private:
    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
    };

    void upload(const std::vector<Vertex>& verts, const std::vector<uint32_t>& idx);

    TerrainParams      params_;
    std::vector<float> heights_; // resolution^2, row-major (z rows, x cols)
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0;
    GLuint waterVao_ = 0, waterVbo_ = 0;
    GLsizei indexCount_ = 0;
};
