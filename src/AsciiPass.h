#pragma once

#include "Shader.h"

#include <glad/gl.h>
#include <glm/glm.hpp>

struct AsciiSettings {
    int   mode     = 1;       // 0 = off (normal render), 1 = ASCII only, 2 = full color
    float cellSize = 10.0f;   // cell height in window points (scaled for Retina)
    float exposure = 1.2f;    // scene brightness multiplier before picking glyphs
    float gamma    = 0.65f;   // <1 lifts shadows toward brighter glyphs, >1 darkens
    float squareAt = 0.72f;   // brightness at/above which a cell gets the square
    float blankBelow = 0.015f; // only cells darker than this are left blank
    bool  blockTop = true;    // brightest level is a filled square (like U+25A0)
    float blockSize = 0.8f;   // square side as a fraction of the cell width
    char  ramp[64] = " .:-=+*#%@";     // dark -> bright (printable ASCII only)
    bool  colorGlyphs = true; // ASCII only: glyphs take each cell's voted scene color
    float voteTol  = 0.12f;   // color distance at which two samples count as the same color
    bool  edges    = true;    // depth-edge glyphs: | \ _ /
    float edgeThreshold = 0.08f; // how sharp a depth change counts as an edge
    float edgeMinFrac   = 0.05f; // share of a cell's pixels that must be edge pixels
    float edgeMaxDist   = 60.0f;  // meters: no edge glyphs on anything farther away
    char  edgeChars[5]  = "|\\_/"; // vertical, \ diagonal, horizontal, / diagonal
    glm::vec3 fg{0.92f, 0.92f, 0.92f};  // ASCII-only glyph color when not colored
    glm::vec3 bg{0.0f, 0.0f, 0.0f};     // ASCII-only background
    float bgDim = 1.0f;       // full color: background brightness (1 = true scene color)
    float contrast = 0.5f;    // full color: glyph lighter (dark cells) / darker (bright cells)
    float glyphSat  = 1.8f;   // full color: glyph saturation relative to the background
    float hueShift  = 20.0f;  // full color: glyph hue offset from the background, degrees
    float hueJitter = 12.0f;  // full color: random extra hue offset per cell, +/- degrees
};

// Object IDs written by the scene shaders to color attachment 1 (R8, id / 255).
namespace objid {
constexpr int Sky = 0, Terrain = 1, Water = 2;
constexpr int VegetationBase = 10;   // + Vegetation::Kind
}

// Renders the scene offscreen, then redraws it as a grid of font glyphs.
// Font: Cousine (monospace, from Dear ImGui), embedded at build time.
class AsciiPass {
public:
    AsciiPass();
    ~AsciiPass();
    AsciiPass(const AsciiPass&) = delete;
    AsciiPass& operator=(const AsciiPass&) = delete;

    // Bind the offscreen scene target, (re)sized to the framebuffer.
    void beginScene(int fbw, int fbh);
    // Draw the scene as glyphs into framebuffer 0. pxPerPoint = Retina scale.
    // nearZ/farZ: the scene projection's clip planes (for linear depth).
    void draw(const AsciiSettings& s, int fbw, int fbh, float pxPerPoint, float nearZ, float farZ);

    int cols() const { return cols_; }
    int rows() const { return rows_; }

private:
    void bakeAtlas(int cellH, float blockSize);
    void resizeCells(int cols, int rows);

    static constexpr int kTiles = 96;   // ASCII 32..126 + filled square
    static constexpr int kBlockTile = 95;

    Shader edgeShader_, cellShader_, glyphShader_;
    GLuint vao_ = 0;
    GLuint sceneFbo_ = 0, sceneTex_ = 0, sceneDepth_ = 0, idTex_ = 0;
    GLuint edgeFbo_ = 0, edgeTex_ = 0;   // full-res edge directions
    GLuint cellFbo_ = 0, cellTex_ = 0, cellEdgeTex_ = 0;
    GLuint atlasTex_ = 0;
    int sceneW_ = 0, sceneH_ = 0;
    int cols_ = 0, rows_ = 0;
    int cellW_ = 0, cellH_ = 0;          // pixels
    float blockSize_ = 0.0f;
};
