#pragma once

#include <array>
#include <cstdint>

// Seeded 2D Perlin (gradient) noise. Deterministic across platforms:
// the permutation is shuffled with std::mt19937 (standardized output)
// and our own Fisher-Yates, not std::shuffle (implementation-defined).
class PerlinNoise {
public:
    explicit PerlinNoise(uint32_t seed = 0);

    // Returns roughly [-1, 1].
    float noise(float x, float y) const;

    // Fractal Brownian motion: sum of octaves. Normalized to roughly [-1, 1].
    float fbm(float x, float y, int octaves, float persistence, float lacunarity) const;

private:
    std::array<uint8_t, 512> perm_{};
};
