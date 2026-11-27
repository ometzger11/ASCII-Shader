#include "Noise.h"

#include <cmath>
#include <random>

namespace {

float fade(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }
float lerp(float a, float b, float t) { return a + t * (b - a); }

// 8 gradient directions (unit-ish), picked by hash.
float grad(uint8_t hash, float x, float y) {
    switch (hash & 7) {
        case 0: return  x + y;
        case 1: return -x + y;
        case 2: return  x - y;
        case 3: return -x - y;
        case 4: return  x;
        case 5: return -x;
        case 6: return  y;
        default: return -y;
    }
}

} // namespace

PerlinNoise::PerlinNoise(uint32_t seed) {
    std::array<uint8_t, 256> p{};
    for (int i = 0; i < 256; ++i) p[i] = static_cast<uint8_t>(i);

    std::mt19937 rng(seed);
    for (int i = 255; i > 0; --i) {
        int j = static_cast<int>(rng() % static_cast<uint32_t>(i + 1));
        std::swap(p[i], p[j]);
    }
    for (int i = 0; i < 512; ++i) perm_[i] = p[i & 255];
}

float PerlinNoise::noise(float x, float y) const {
    float fx = std::floor(x), fy = std::floor(y);
    int xi = static_cast<int>(fx) & 255;
    int yi = static_cast<int>(fy) & 255;
    float xf = x - fx, yf = y - fy;

    float u = fade(xf), v = fade(yf);

    uint8_t aa = perm_[perm_[xi] + yi];
    uint8_t ab = perm_[perm_[xi] + yi + 1];
    uint8_t ba = perm_[perm_[xi + 1] + yi];
    uint8_t bb = perm_[perm_[xi + 1] + yi + 1];

    float x1 = lerp(grad(aa, xf, yf),        grad(ba, xf - 1.0f, yf),        u);
    float x2 = lerp(grad(ab, xf, yf - 1.0f), grad(bb, xf - 1.0f, yf - 1.0f), u);
    // 2D Perlin with these gradients peaks near ±1; scale slightly toward [-1,1].
    return lerp(x1, x2, v) * 0.9f;
}

float PerlinNoise::fbm(float x, float y, int octaves, float persistence, float lacunarity) const {
    float sum = 0.0f, amp = 1.0f, freq = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum  += amp * noise(x * freq, y * freq);
        norm += amp;
        amp  *= persistence;
        freq *= lacunarity;
    }
    return norm > 0.0f ? sum / norm : 0.0f;
}
