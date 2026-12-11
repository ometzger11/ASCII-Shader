#include "Settings.h"
#include "UiWidgets.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>
#endif

namespace {

Param F(const char* sec, const char* key, const char* label, float* v, float lo, float hi,
        const char* fmt = "%.3f", bool log = false) {
    Param p{sec, key, label, Param::Float, v};
    p.lo = lo; p.hi = hi; p.fmt = fmt; p.log = log;
    return p;
}
Param I(const char* sec, const char* key, const char* label, int* v, int lo, int hi) {
    Param p{sec, key, label, Param::Int, v};
    p.lo = static_cast<float>(lo); p.hi = static_cast<float>(hi);
    return p;
}
Param B(const char* sec, const char* key, const char* label, bool* v) {
    return Param{sec, key, label, Param::Bool, v};
}
Param C(const char* sec, const char* key, const char* label, glm::vec3* v) {
    return Param{sec, key, label, Param::Color, v};
}
Param T(const char* sec, const char* key, const char* label, char* buf, int size) {
    Param p{sec, key, label, Param::Text, buf};
    p.size = size;
    return p;
}
Param Cb(const char* sec, const char* key, const char* label, int* v, const char* items, int count) {
    Param p{sec, key, label, Param::Combo, v};
    p.items = items;
    p.hi = static_cast<float>(count - 1);
    return p;
}

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string valueText(const Param& p) {
    char buf[96];
    switch (p.type) {
    case Param::Float: std::snprintf(buf, sizeof(buf), "%.6g", *static_cast<float*>(p.ptr)); break;
    case Param::Int:
    case Param::Combo: std::snprintf(buf, sizeof(buf), "%d", *static_cast<int*>(p.ptr)); break;
    case Param::U32:   std::snprintf(buf, sizeof(buf), "%u", *static_cast<uint32_t*>(p.ptr)); break;
    case Param::Bool:  return *static_cast<bool*>(p.ptr) ? "true" : "false";
    case Param::Color: {
        const glm::vec3& c = *static_cast<glm::vec3*>(p.ptr);
        std::snprintf(buf, sizeof(buf), "%.6g %.6g %.6g", c.x, c.y, c.z);
        break;
    }
    case Param::Vec2: {
        const glm::vec2& c = *static_cast<glm::vec2*>(p.ptr);
        std::snprintf(buf, sizeof(buf), "%.6g %.6g", c.x, c.y);
        break;
    }
    case Param::Text: return std::string("\"") + static_cast<char*>(p.ptr) + "\"";
    }
    return buf;
}

void parseValue(const Param& p, const std::string& v) {
    switch (p.type) {
    case Param::Float: *static_cast<float*>(p.ptr) = std::strtof(v.c_str(), nullptr); break;
    case Param::Int:
    case Param::Combo: {
        int x = static_cast<int>(std::strtol(v.c_str(), nullptr, 10));
        if (p.type == Param::Combo) x = std::clamp(x, 0, static_cast<int>(p.hi));
        *static_cast<int*>(p.ptr) = x;
        break;
    }
    case Param::U32:   *static_cast<uint32_t*>(p.ptr) = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 10)); break;
    case Param::Bool:  *static_cast<bool*>(p.ptr) = (v == "true" || v == "1"); break;
    case Param::Color: {
        glm::vec3& c = *static_cast<glm::vec3*>(p.ptr);
        std::istringstream in(v);
        in >> c.x >> c.y >> c.z;
        break;
    }
    case Param::Vec2: {
        glm::vec2& c = *static_cast<glm::vec2*>(p.ptr);
        std::istringstream in(v);
        in >> c.x >> c.y;
        break;
    }
    case Param::Text: {
        // Everything between the first and last quote, so spaces and quotes survive.
        size_t a = v.find('"'), b = v.rfind('"');
        std::string s = (a != std::string::npos && b > a) ? v.substr(a + 1, b - a - 1) : v;
        char* dst = static_cast<char*>(p.ptr);
        std::snprintf(dst, static_cast<size_t>(p.size), "%s", s.c_str());
        break;
    }
    }
}

} // namespace

std::vector<Param> describe(SceneParams& s) {
    TerrainParams& t = s.terrain;
    VegetationParams& v = s.veg;
    ViewParams& w = s.view;
    AsciiSettings& a = s.ascii;
    const char* L = "%.4f";
    std::vector<Param> out = {
        Cb("ascii", "mode", "Mode", &a.mode, "Off\0ASCII only\0Full color\0", 3),
        F("ascii", "cellSize", "Cell size", &a.cellSize, 4, 32, "%.0f pt"),
        F("ascii", "exposure", "Exposure", &a.exposure, 0.2f, 4),
        F("ascii", "gamma", "Gamma", &a.gamma, 0.3f, 3),
        T("ascii", "ramp", "Ramp (first = blank)", a.ramp, sizeof(a.ramp)),
        B("ascii", "blockTop", "Square for brightest", &a.blockTop),
        F("ascii", "blockSize", "Square size", &a.blockSize, 0.3f, 1),
        F("ascii", "squareAt", "Square above", &a.squareAt, 0.3f, 1),
        F("ascii", "blankBelow", "Blank below", &a.blankBelow, 0, 0.2f),
        B("ascii", "colorGlyphs", "Colored glyphs", &a.colorGlyphs),
        C("ascii", "fg", "Glyph color", &a.fg),
        C("ascii", "bg", "Background (ASCII only)", &a.bg),
        F("ascii", "bgDim", "Background (full color)", &a.bgDim, 0, 1),
        F("ascii", "contrast", "Glyph contrast", &a.contrast, 0, 1),
        F("ascii", "glyphSat", "Glyph saturation", &a.glyphSat, 0, 4, "%.2f"),
        F("ascii", "hueShift", "Glyph hue shift", &a.hueShift, -180, 180, "%.0f deg"),
        F("ascii", "hueJitter", "Glyph hue jitter", &a.hueJitter, 0, 90, "%.0f deg"),
        F("ascii", "voteTol", "Color vote tolerance", &a.voteTol, 0.01f, 0.5f),
        B("ascii", "edges", "Edge glyphs", &a.edges),
        F("ascii", "edgeThreshold", "Edge threshold", &a.edgeThreshold, 0.005f, 2, "%.3f", true),
        F("ascii", "edgeMinFrac", "Edge coverage", &a.edgeMinFrac, 0.01f, 0.5f),
        F("ascii", "edgeMaxDist", "Edge max distance", &a.edgeMaxDist, 5, 2000, "%.0f m", true),
        T("ascii", "edgeChars", "Edge chars | \\ _ /", a.edgeChars, sizeof(a.edgeChars)),

        Param{"terrain", "seed", "Seed", Param::U32, &t.seed},
        F("terrain", "noiseScale", "Noise scale", &t.noiseScale, 0.001f, 0.05f, L, true),
        I("terrain", "octaves", "Octaves", &t.octaves, 1, 10),
        F("terrain", "persistence", "Persistence", &t.persistence, 0.1f, 0.9f),
        F("terrain", "lacunarity", "Lacunarity", &t.lacunarity, 1.5f, 3.5f),
        F("terrain", "redistribution", "Redistribution", &t.redistribution, 0.5f, 4),
        F("terrain", "heightScale", "Height scale", &t.heightScale, 1, 150),
        F("terrain", "waterLevel", "Water level", &t.waterLevel, -1, 1),
        Param{"terrain", "offset", "Offset", Param::Vec2, &t.offset},
        F("terrain", "islandMaxArea", "Max island area", &t.islandMaxArea, 200, 50000, "%.0f m2", true),
        I("terrain", "resolution", "Resolution", &t.resolution, 16, 1024),
        F("terrain", "size", "Size", &t.size, 50, 1000),

        B("vegetation", "enabled", "Enabled", &v.enabled),
        F("vegetation", "forestCoverage", "Forest coverage", &v.forestCoverage, 0, 1),
        F("vegetation", "forestScale", "Patch scale", &v.forestScale, 0.002f, 0.05f, L, true),
        F("vegetation", "forestEdge", "Edge softness", &v.forestEdge, 0, 1),
        F("vegetation", "clearings", "Clearings", &v.clearings, 0, 0.8f),
        F("vegetation", "forestDensity", "Forest density", &v.forestDensity, 0, 2),
        F("vegetation", "openTreeDensity", "Open-land trees", &v.openTreeDensity, 0, 3),
        F("vegetation", "coniferShare", "Conifer share", &v.coniferShare, 0, 1),
        F("vegetation", "bushDensity", "Bushes", &v.bushDensity, 0, 3),
        F("vegetation", "flowerDensity", "Flowers", &v.flowerDensity, 0, 3),
        F("vegetation", "grassDensity", "Grass", &v.grassDensity, 0, 3),
        F("vegetation", "rockDensity", "Rocks", &v.rockDensity, 0, 3),
        F("vegetation", "sway", "Wind", &v.sway, 0, 3),
        F("vegetation", "palmDensity", "Palms", &v.palmDensity, 0, 3),
        F("vegetation", "shellDensity", "Shells", &v.shellDensity, 0, 3),
        F("vegetation", "deerDensity", "Deer herds", &v.deerDensity, 0, 3),
        F("vegetation", "crabDensity", "Crabs (islands)", &v.crabDensity, 0, 3),

        B("view", "shadowsOn", "Shadows", &w.shadowsOn),
        F("view", "shadowRange", "Shadow range", &w.shadowRange, 30, 400, "%.0f m"),
        F("view", "fogDensity", "Fog density", &w.fogDensity, 0, 0.01f, L),
        F("view", "waterClarity", "Water clarity", &w.waterClarity, 0, 1),
        F("view", "tideAmount", "Tide", &w.tideAmount, 0, 3, "%.2f m"),
        F("view", "waveAmount", "Waves", &w.waveAmount, 0, 1, "%.2f m"),
        F("view", "foamAmount", "Foam", &w.foamAmount, 0, 2),
        F("view", "swellAmount", "Ocean swell", &w.swellAmount, 1, 8),
        F("view", "chopAmount", "Choppiness", &w.chopAmount, 0, 2),
        F("view", "sunAzimuth", "Sun azimuth", &w.sunAzimuth, 0, 6.283f),
        F("view", "sunElevation", "Sun elevation", &w.sunElevation, 0.05f, 1.57f),
        Cb("view", "sunStyle", "Sun style", &w.sunStyle, "Cartoon\0Realistic\0", 2),
        F("view", "sunSize", "Sun size", &w.sunSize, 0.01f, 0.2f),
    };
    return out;
}

std::vector<Param> describe(AppSettings& s) {
    return {
        I("display", "maxFps", "Max FPS (0 = unlimited)", &s.maxFps, 0, 360),
        B("display", "vsync", "VSync", &s.vsync),
        B("display", "fullscreen", "Fullscreen", &s.fullscreen),
        F("display", "uiScale", "UI scale", &s.uiScale, 0.75f, 2.0f, "%.2f"),
        B("display", "showPanel", "Show parameter panel", &s.showPanel),
        F("controls", "mouseSens", "Mouse sensitivity", &s.mouseSens, 0.1f, 5.0f, "%.2f", true),
        B("controls", "invertY", "Invert mouse Y", &s.invertY),
        F("controls", "walkSpeed", "Walk speed", &s.walkSpeed, 1, 20, "%.1f m/s"),
        F("controls", "sprintSpeed", "Sprint speed", &s.sprintSpeed, 2, 40, "%.1f m/s"),
        F("camera", "walkFov", "Walking field of view", &s.walkFov, 40, 110, "%.0f deg"),
        F("camera", "orbitFov", "Orbit field of view", &s.orbitFov, 30, 90, "%.0f deg"),
    };
}

bool loadIni(const std::string& path, const std::vector<Param>& params) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line, section;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = line.substr(1, line.size() - 2);
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        for (const Param& p : params)
            if (section == p.section && key == p.key) parseValue(p, val);
    }
    return true;
}

bool saveIni(const std::string& path, const std::vector<Param>& params, const char* header) {
    std::ofstream out(path);
    if (!out) return false;
    out << "# " << header << "\n";
    const char* section = "";
    for (const Param& p : params) {
        if (std::strcmp(section, p.section) != 0) {
            section = p.section;
            out << "\n[" << section << "]\n";
        }
        out << p.key << " = " << valueText(p) << "\n";
    }
    return static_cast<bool>(out);
}

bool editParam(const Param& p) {
    switch (p.type) {
    case Param::Float: {
        ImGuiSliderFlags f = p.log ? ImGuiSliderFlags_Logarithmic : 0;
        return ui::SliderFloat(p.label, static_cast<float*>(p.ptr), p.lo, p.hi, p.fmt, f);
    }
    case Param::Int:
        return ui::SliderInt(p.label, static_cast<int*>(p.ptr), static_cast<int>(p.lo), static_cast<int>(p.hi));
    case Param::U32:   return ImGui::InputScalar(p.label, ImGuiDataType_U32, p.ptr);
    case Param::Bool:  return ImGui::Checkbox(p.label, static_cast<bool*>(p.ptr));
    case Param::Color: return ImGui::ColorEdit3(p.label, &static_cast<glm::vec3*>(p.ptr)->x);
    case Param::Vec2:  return ImGui::DragFloat2(p.label, &static_cast<glm::vec2*>(p.ptr)->x, 1.0f);
    case Param::Text:  return ImGui::InputText(p.label, static_cast<char*>(p.ptr), static_cast<size_t>(p.size));
    case Param::Combo: return ImGui::Combo(p.label, static_cast<int*>(p.ptr), p.items);
    }
    return false;
}

std::string paramText(const Param& p) {
    if (p.type == Param::Float) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), p.fmt, *static_cast<float*>(p.ptr));
        return buf;
    }
    if (p.type == Param::Combo) {
        // Walk the "\0"-separated list to the selected name.
        const char* s = p.items;
        for (int i = *static_cast<int*>(p.ptr); i > 0 && *s; --i) s += std::strlen(s) + 1;
        return s;
    }
    return valueText(p);
}

void copyParam(const Param& dst, const Param& src) {
    parseValue(dst, valueText(src));
}

bool paramEqual(const Param& a, const Param& b) {
    return valueText(a) == valueText(b);
}

void limitFrameRate(int maxFps) {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    if (maxFps <= 0) {
        next = clock::now();
        return;
    }
#ifdef _WIN32
    static bool fineTimer = (timeBeginPeriod(1), true);   // 1 ms sleeps instead of ~15 ms
    (void)fineTimer;
#endif
    const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(1.0 / maxFps));
    next += period;
    auto now = clock::now();
    if (next < now - period) next = now;   // fell far behind (e.g. a slow regen): don't race to catch up
    // Sleep most of the wait, then spin the last ~2 ms for accuracy.
    while (next - clock::now() > std::chrono::milliseconds(2))
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    while (clock::now() < next) {}
}
