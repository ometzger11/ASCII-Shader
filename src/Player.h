#pragma once

#include <glm/glm.hpp>

struct GLFWwindow;
class Terrain;
class ColliderGrid;

// First-person walker: mouse look, WASD, jump, gravity, terrain-height collision.
class Player {
public:
    float eyeHeight   = 1.7f;
    float walkSpeed   = 5.0f;
    float sprintSpeed = 11.0f;
    float jumpSpeed   = 6.0f;
    float gravity     = 18.0f;
    float sensitivity = 0.0025f;
    bool  invertY     = false;
    float radius      = 0.35f;  // body radius for obstacle collision
    float stepHeight  = 0.4f;   // obstacles lower than this can be stepped onto

    // Place the player's feet at (x, z), dropping in from `dropHeight` above the ground.
    void spawn(const Terrain& terrain, float x, float z, float yaw, float dropHeight = 3.0f);

    void resetMouse(GLFWwindow* window);
    void update(GLFWwindow* window, const Terrain& terrain, const ColliderGrid& obstacles,
                float dt, bool keyboardEnabled, bool mouseLook = true);

    glm::vec3 eyePosition() const { return feet_ + glm::vec3(0.0f, eyeHeight, 0.0f); }
    glm::vec3 forward() const;
    glm::mat4 view() const;
    bool grounded() const { return grounded_; }
    float leapCooldownRemaining() const { return leapCooldownRemaining_; }

private:
    glm::vec3 feet_{0.0f};
    float yaw_ = 0.0f, pitch_ = 0.0f;
    float velY_ = 0.0f;
    glm::vec3 leapVelocity_{0.0f};
    float leapCooldownRemaining_ = 0.0f;
    bool grounded_ = false;
    bool leapActive_ = false;
    bool leapKeyWasDown_ = false;
    double lastX_ = 0.0, lastY_ = 0.0;
};
