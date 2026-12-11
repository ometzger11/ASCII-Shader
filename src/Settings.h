#pragma once

#include "AsciiPass.h"
#include "Terrain.h"
#include "Vegetation.h"

#include <string>
#include <vector>

// Water, sky and lighting knobs from the "View" section of the panel.
struct ViewParams {
    float fogDensity   = 0.002f;
    float waterClarity = 0.5f;   // 0 = opaque, 1 = fully see-through (straight down)
    float tideAmount   = 0.72f;  // meters the water rises/falls over a slow tide cycle
    float waveAmount   = 0.4f;   // meters of rolling wave height
    float foamAmount   = 1.2f;   // surf/shore foam on the water (0 none .. 2 lots)
    float swellAmount  = 4.0f;   // open-ocean wave height as a multiple of shore waves
    float chopAmount   = 1.0f;   // crest sharpening in open water
    int   sunStyle     = 1;      // 0 = cartoon, 1 = realistic
    float sunSize      = 0.06f;  // angular radius (radians)
    bool  shadowsOn    = true;
    float shadowRange  = 110.0f; // half-size (m) of the shadowed area around you when walking
    float sunAzimuth   = 0.8f;
    float sunElevation = 0.7f;
};

// Every scene parameter: what "Reset params" goes back to, and what the
// "Change defaults" screen edits. Saved to defaults.ini.
struct SceneParams {
    TerrainParams    terrain;
    VegetationParams veg;
    ViewParams       view;
    AsciiSettings    ascii;
};

// App preferences from the Settings screen. Saved to settings.ini.
struct AppSettings {
    int   maxFps       = 0;      // 0 = unlimited
    bool  vsync        = true;
    bool  fullscreen   = false;
    float uiScale      = 1.0f;
    float mouseSens    = 1.0f;   // multiplier on the base look speed
    bool  invertY      = false;
    float walkFov      = 70.0f;  // degrees
    float orbitFov     = 60.0f;
    float walkSpeed    = 5.0f;   // m/s
    float sprintSpeed  = 11.0f;
    bool  showPanel    = true;   // parameter panel visible in the scene
};

// One editable value, described once and used by the ini files and the menus.
struct Param {
    enum Type { Float, Int, U32, Bool, Color, Vec2, Text, Combo };
    const char* section;   // ini section and menu group
    const char* key;       // ini key
    const char* label;     // menu label
    Type  type;
    void* ptr;
    float lo = 0.0f, hi = 1.0f;
    const char* fmt = "%.3f";
    bool  log = false;     // logarithmic slider
    int   size = 0;        // Text: buffer size; Combo: unused
    const char* items = nullptr;  // Combo: "\0"-separated names
};

std::vector<Param> describe(SceneParams& p);
std::vector<Param> describe(AppSettings& s);

// key = value lines under [section] headers. Unknown keys are ignored, so old
// files keep working. load() returns false if the file couldn't be opened.
bool loadIni(const std::string& path, const std::vector<Param>& params);
bool saveIni(const std::string& path, const std::vector<Param>& params, const char* header);

// One editor row for a parameter (slider, checkbox, color, ...). Returns true on change.
bool editParam(const Param& p);
// Value as short text, for the "factory" column.
std::string paramText(const Param& p);
// Copy src's value into dst (same description, different structs).
void copyParam(const Param& dst, const Param& src);
// True if the two parameters (same description, different structs) hold equal values.
bool paramEqual(const Param& a, const Param& b);

// Sleep until the next frame is due (no-op when maxFps <= 0).
void limitFrameRate(int maxFps);
