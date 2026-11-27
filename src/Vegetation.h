#pragma once

#include "Collision.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <array>
#include <vector>

class Terrain;
class Shader;

struct VegetationParams {
    bool  enabled         = true;
    // Forests
    float forestCoverage  = 0.40f;  // 0..1, fraction of land that is forest (measured, not guessed)
    float forestScale     = 0.010f; // frequency of forest patches (lower = bigger forests)
    float forestEdge      = 0.25f;  // 0 = hard forest border, 1 = very gradual thinning
    float clearings       = 0.15f;  // 0..1, fraction of forest punched out as glades
    float forestDensity   = 1.0f;   // tree density inside forests
    float openTreeDensity = 0.5f;   // lone trees outside forests

    float bushDensity     = 1.0f;
    float flowerDensity   = 1.0f;
    float grassDensity    = 1.0f;
    float rockDensity     = 1.0f;
    float sway            = 1.0f;   // wind strength multiplier
};

class Vegetation {
public:
    enum Kind { Pine, Broadleaf, Bush, Flower, Grass, Rock, KindCount };

    Vegetation() = default;
    ~Vegetation();
    Vegetation(const Vegetation&) = delete;
    Vegetation& operator=(const Vegetation&) = delete;

    // Builds meshes on first call; scatters instances over the terrain.
    void generate(const Terrain& terrain, const VegetationParams& p);
    // Shader must already be bound with camera/light uniforms set.
    void draw(const Shader& shader, float swayStrength) const;

    size_t instanceCount(Kind k) const { return meshes_[k].instanceCount; }
    // Base positions of all trees (pines + broadleaf) from the last generate().
    const std::vector<glm::vec3>& treePositions() const { return treePositions_; }
    // Trunks and rocks, for player collision.
    const ColliderGrid& colliders() const { return colliders_; }
    static const char* kindName(Kind k);

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec3 color;
        float     tintWeight; // 1 = use the instance tint as color (flower heads)
    };
    struct Instance {
        glm::vec3 pos;
        float     scale;
        float     rotation;
        float     variation; // brightness multiplier for vertex colors
        glm::vec3 tint;
    };

private:
    struct Mesh {
        GLuint  vao = 0, vbo = 0, instVbo = 0;
        GLsizei vertexCount = 0;
        GLsizei instanceCount = 0;
        float   sway = 0.0f;
    };

    void buildMeshes();

    std::array<Mesh, KindCount> meshes_{};
    std::vector<glm::vec3> treePositions_;
    ColliderGrid colliders_;
    bool built_ = false;
};
