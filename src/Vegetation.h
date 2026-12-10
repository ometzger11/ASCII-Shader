#pragma once

#include "Collision.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <array>
#include <cstdint>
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
    float coniferShare    = 0.25f;   // 0 = mostly broadleaf, 1 = mostly pines (before elevation bias)

    float bushDensity     = 1.0f;
    float flowerDensity   = 1.2f;
    float grassDensity    = 1.5f;
    float rockDensity     = 1.2f;
    float sway            = 1.6f;   // wind strength multiplier

    // Island biome (islands are detected by Terrain; see TerrainParams::islandMaxArea)
    float palmDensity     = 1.0f;
    float shellDensity    = 1.0f;
    float crabDensity     = 1.0f;

    // Wildlife
    float deerDensity     = 1.0f;   // herds of deer roaming the grassland
};

class Vegetation {
public:
    enum Kind { Pine, Broadleaf, Bush, Flower, Grass, Rock, Palm, Shell, Crab, Deer, KindCount };

    Vegetation() = default;
    ~Vegetation();
    Vegetation(const Vegetation&) = delete;
    Vegetation& operator=(const Vegetation&) = delete;

    // (Re)builds the procedural mesh variants when the seed changes; scatters instances.
    void generate(const Terrain& terrain, const VegetationParams& p);
    // Per-frame animation (crabs, deer). `player` is used to make animals flee.
    void update(float dt, const Terrain& terrain, const glm::vec3& player);
    // Shader must already be bound with camera/light uniforms set.
    void draw(const Shader& shader, float swayStrength) const;

    size_t instanceCount(Kind k) const;
    static const char* kindName(Kind k);

    // Base positions of all trees (pines + broadleaf) from the last generate().
    const std::vector<glm::vec3>& treePositions() const { return treePositions_; }
    // Current deer positions (ground level).
    std::vector<glm::vec3> deerPositions() const;
    // Trunks and rocks, for player collision.
    const ColliderGrid& colliders() const { return colliders_; }

    // Vertex color modes (Vertex::mode)
    static constexpr float kModePlain = 0.0f; // color * brightness variation (bark, stems, rock)
    static constexpr float kModeTint  = 1.0f; // replaced by the instance tint (flower petals)
    static constexpr float kModeLeaf  = 2.0f; // color * instance tint * variation (foliage)
    static constexpr float kModeBirch = 3.0f; // plain + procedural dark birch marks in the shader
    static constexpr float kModeSpots = 4.0f; // plain + procedural pale fawn spots in the shader

    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec3 color;
        float     mode;
    };
    struct Instance {
        glm::vec3 pos;
        float     scale;
        float     rotation;  // yaw
        float     variation; // brightness multiplier
        float     stretch;   // horizontal (xz) scale relative to height
        float     lean;      // shear: x offset per unit height
        glm::vec3 tint;      // leaf tint / petal color
        glm::vec2 tilt;      // x = pitch (nose up, about local z), y = roll (+z side up, about local x)
        uint32_t  variant;   // which mesh variant (CPU only; ignored by the shader)
    };

private:
    struct Mesh {
        GLuint  vao = 0, vbo = 0, instVbo = 0;
        GLsizei vertexCount = 0;
        GLsizei instanceCount = 0;
        float   sway = 0.0f;
        float   ao = 0.0f;   // model height over which it brightens from dark base (0 = off)
    };

    enum class CrabState { Idle, Walk, Watch, BackOff, Burrowed };
    struct CrabAgent {
        glm::vec2 pos;
        float yaw;        // crab faces local +x; walks sideways along local z
        float targetYaw;  // yaw turns toward this at a capped rate
        float side;       // +1 / -1 sideways walking direction
        float speed;
        float timer;      // time left in the current state
        float moveLeft;   // distance left to cover when backing off
        float depth;      // 0 = on the surface, 1 = fully burrowed
        CrabState state;
        float scale, variation;
        float bobPhase;
        float pitch, roll;  // smoothed ground-following tilt
    };

    // Deer: a herd wanders; each deer follows its spot in the herd, grazing in between.
    enum class DeerState { Graze, Stand, Walk, Watch, Flee };
    enum class DeerType { Doe, Buck, Fawn };
    struct Herd {
        glm::vec2 center, target;
        float timer;       // time until a new wander target
        float rush;        // >0: herd is fleeing (center moves fast)
    };
    struct DeerAgent {
        glm::vec2 pos;
        float yaw, targetYaw;
        int   herd;
        glm::vec2 offset;  // spot relative to the herd center
        DeerState state;
        DeerType  type;
        float timer;       // time left in the current state
        float speed;       // current ground speed (eased)
        float gait;        // leg cycle phase
        float neck, head;  // current neck pitch and head pitch (relative to neck)
        float liftTimer;   // while grazing: time until the head comes up for a look
        float bodyPitch;   // smoothed ground-following pitch
        float noticeTimer; // reaction delay once the player is near (<0 = not noticed)
        float calmTimer;   // after a look, ignore the player for this long
        float scale, variation, phase;
    };

    void buildMeshes(uint32_t seed);
    void updateDeer(float dt, const Terrain& terrain, glm::vec2 player, glm::vec2 playerVel);
    void uploadDeer(const Terrain& terrain);
    bool deerCanStand(const Terrain& terrain, glm::vec2 q) const;
    // True if a circle at q (radius r) overlaps a tree trunk or rock.
    bool hitsObstacle(glm::vec2 q, float r) const;
    void destroyMeshes();
    bool onBeach(const Terrain& terrain, float x, float z) const;
    void uploadCrabs(const Terrain& terrain);

    std::array<std::vector<Mesh>, KindCount> meshes_{};
    bool     built_ = false;
    uint32_t meshSeed_ = 0;
    std::vector<glm::vec3> treePositions_;
    ColliderGrid colliders_;
    std::vector<CrabAgent> crabs_;
    uint32_t crabRng_ = 1;
    std::vector<Herd> herds_;
    std::vector<DeerAgent> deer_;
    uint32_t deerRng_ = 1;
    float time_ = 0.0f;
    glm::vec2 lastPlayer_{1e6f};
    bool hasLastPlayer_ = false;
};
