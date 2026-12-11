#include "Player.h"
#include "Collision.h"
#include "Terrain.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

void Player::spawn(const Terrain& terrain, float x, float z, float yaw, float dropHeight) {
    feet_ = glm::vec3(x, terrain.heightAt(x, z) + dropHeight, z);
    yaw_ = yaw;
    pitch_ = 0.0f;
    velY_ = 0.0f;
    leapVelocity_ = glm::vec3(0.0f);
    leapCooldownRemaining_ = 0.0f;
    leapKeyWasDown_ = false;
    leapActive_ = false;
    grounded_ = false;
}

void Player::resetMouse(GLFWwindow* window) {
    glfwGetCursorPos(window, &lastX_, &lastY_);
}

glm::vec3 Player::forward() const {
    return glm::vec3(std::cos(pitch_) * std::cos(yaw_),
                     std::sin(pitch_),
                     std::cos(pitch_) * std::sin(yaw_));
}

glm::mat4 Player::view() const {
    glm::vec3 eye = eyePosition();
    return glm::lookAt(eye, eye + forward(), glm::vec3(0.0f, 1.0f, 0.0f));
}

void Player::update(GLFWwindow* window, const Terrain& terrain, const ColliderGrid& obstacles,
                    float dt, bool keyboardEnabled, bool mouseLook) {
    leapCooldownRemaining_ = std::max(0.0f, leapCooldownRemaining_ - dt);

    // --- Mouse look (paused while the cursor is free for the menu) ---
    double mx, my;
    glfwGetCursorPos(window, &mx, &my);
    if (mouseLook) {
        yaw_   += static_cast<float>(mx - lastX_) * sensitivity;
        pitch_ -= static_cast<float>(my - lastY_) * sensitivity * (invertY ? -1.0f : 1.0f);
        pitch_  = std::clamp(pitch_, -1.55f, 1.55f);
    }
    lastX_ = mx;
    lastY_ = my;

    // --- Horizontal movement (relative to yaw, ignoring pitch) ---
    glm::vec3 fwd(std::cos(yaw_), 0.0f, std::sin(yaw_));
    glm::vec3 right(-fwd.z, 0.0f, fwd.x);
    glm::vec3 move(0.0f);
    bool jump = false, sprint = false;
    bool leapKeyDown = glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS;
    bool leapPressed = keyboardEnabled && leapKeyDown && !leapKeyWasDown_;
    leapKeyWasDown_ = leapKeyDown;
    if (keyboardEnabled) {
        auto down = [&](int key) { return glfwGetKey(window, key) == GLFW_PRESS; };
        if (down(GLFW_KEY_W)) move += fwd;
        if (down(GLFW_KEY_S)) move -= fwd;
        if (down(GLFW_KEY_D)) move += right;
        if (down(GLFW_KEY_A)) move -= right;
        jump   = down(GLFW_KEY_SPACE);
        sprint = down(GLFW_KEY_LEFT_SHIFT) || down(GLFW_KEY_RIGHT_SHIFT);
    }
    if (glm::dot(move, move) > 0.0f) {
        const float moveSpeed = sprint ? sprintSpeed : walkSpeed;
        if (leapActive_)
            leapVelocity_ += glm::normalize(move) * (moveSpeed * 0.18f * dt);
        else
            feet_ += glm::normalize(move) * moveSpeed * dt;
    }
    if (leapPressed && leapCooldownRemaining_ <= 0.0f) {
        const glm::vec3 cameraDirection = forward();
        const glm::vec3 launch = cameraDirection * 70.0f;
        const glm::vec3 carriedMove = glm::dot(move, move) > 0.0f
            ? glm::normalize(move) * (sprint ? sprintSpeed : walkSpeed)
            : glm::vec3(0.0f);
        velY_ = std::max(cameraDirection.y * 30.0f + 8.0f, 6.0f);
        grounded_ = false;
        leapVelocity_ = (glm::vec3(launch.x, 0.0f, launch.z) + carriedMove) * 0.3f;
        leapActive_ = true;
        leapCooldownRemaining_ = 3.0f;
    }
    if (leapActive_) feet_ += leapVelocity_ * dt;

    // Stay on the terrain patch.
    const float half = terrain.params().size * 0.5f - 0.5f;
    feet_.x = std::clamp(feet_.x, -half, half);
    feet_.z = std::clamp(feet_.z, -half, half);

    // --- Obstacles: push out of trunks/rocks we can't step over (2 passes for corners) ---
    for (int pass = 0; pass < 2; ++pass) {
        obstacles.query(feet_.x, feet_.z, radius, [&](const Collider& c) {
            if (feet_.y >= c.top - stepHeight) return;  // above it: no sideways block
            glm::vec2 d(feet_.x - c.x, feet_.z - c.z);
            float minDist = c.radius + radius;
            float d2 = glm::dot(d, d);
            if (d2 >= minDist * minDist) return;
            float len = std::sqrt(d2);
            glm::vec2 dir = len > 1e-4f ? d / len : glm::vec2(1.0f, 0.0f);
            feet_.x = c.x + dir.x * minDist;
            feet_.z = c.z + dir.y * minDist;
        });
    }

    // --- Vertical: gravity, jumping, ground collision ---
    if (jump && grounded_) {
        velY_ = jumpSpeed;
        grounded_ = false;
    }
    velY_ -= gravity * dt;
    feet_.y += velY_ * dt;

    // Ground = terrain, or the top of a rock we're standing over.
    float ground = terrain.heightAt(feet_.x, feet_.z);
    obstacles.query(feet_.x, feet_.z, 0.0f, [&](const Collider& c) {
        glm::vec2 d(feet_.x - c.x, feet_.z - c.z);
        if (glm::dot(d, d) < c.radius * c.radius && feet_.y >= c.top - stepHeight)
            ground = std::max(ground, c.top);
    });
    if (feet_.y <= ground) {
        feet_.y = ground;
        velY_ = 0.0f;
        grounded_ = true;
        leapVelocity_ = glm::vec3(0.0f);
        leapActive_ = false;
    } else if (grounded_ && feet_.y - ground < 0.4f && velY_ <= 0.0f) {
        // Walking downhill: stick to the ground instead of hopping off small drops.
        feet_.y = ground;
        velY_ = 0.0f;
    } else {
        grounded_ = false;
    }
}
