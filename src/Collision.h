#pragma once

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

// Vertical cylinder obstacle (tree trunk, rock) on the XZ plane.
struct Collider {
    float x, z;
    float radius;
    float top; // world Y of the top; can be stood on / stepped over if low enough
};

// Uniform grid over the terrain for fast "what's near me" queries.
class ColliderGrid {
public:
    void build(std::vector<Collider> colliders, float worldSize, float cellSize = 4.0f) {
        cols_  = std::move(colliders);
        half_  = worldSize * 0.5f;
        cell_  = cellSize;
        n_     = std::max(1, static_cast<int>(std::ceil(worldSize / cell_)));
        maxR_  = 0.0f;
        cells_.assign(static_cast<size_t>(n_) * n_, {});
        for (size_t i = 0; i < cols_.size(); ++i) {
            cells_[index(cellOf(cols_[i].x), cellOf(cols_[i].z))].push_back(static_cast<int>(i));
            maxR_ = std::max(maxR_, cols_[i].radius);
        }
    }

    // Calls fn(const Collider&) for every collider that could touch a circle at (x, z) of radius r.
    template <class Fn>
    void query(float x, float z, float r, Fn&& fn) const {
        if (cols_.empty()) return;
        float reach = r + maxR_;
        int x0 = cellOf(x - reach), x1 = cellOf(x + reach);
        int z0 = cellOf(z - reach), z1 = cellOf(z + reach);
        for (int cz = z0; cz <= z1; ++cz)
            for (int cx = x0; cx <= x1; ++cx)
                for (int i : cells_[index(cx, cz)]) fn(cols_[i]);
    }

    size_t size() const { return cols_.size(); }

private:
    int cellOf(float v) const {
        return std::clamp(static_cast<int>((v + half_) / cell_), 0, n_ - 1);
    }
    size_t index(int cx, int cz) const { return static_cast<size_t>(cz) * n_ + cx; }

    std::vector<Collider> cols_;
    std::vector<std::vector<int>> cells_;
    float half_ = 0.0f, cell_ = 4.0f, maxR_ = 0.0f;
    int n_ = 1;
};
