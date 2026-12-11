#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "AsciiPass.h"
#include "Menu.h"
#include "Player.h"
#include "Settings.h"
#include "Shader.h"
#include "Shaders.h"
#include "Terrain.h"
#include "UiWidgets.h"
#include "Vegetation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace {

// Float as a C++ literal: "40" -> "40.0f", "0.008" -> "0.008f".
std::string cppFloat(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    std::string s = buf;
    if (s.find_first_of(".e") == std::string::npos) s += ".0";
    return s + "f";
}

// All current settings as default-member lines matching the header structs.
std::string paramsAsCode(const TerrainParams& t, const VegetationParams& v,
                         float fog, float clarity, float sunAz, float sunEl,
                         float tide, float waves, float foam, float swell, float chop,
                         int sunStyle, float sunSize, bool shadows, float shadowRange,
                         const AsciiSettings& a) {
    std::string out;
    char line[160];
    auto f = [&](const char* name, float val) {
        std::snprintf(line, sizeof(line), "    float %-15s = %s;\n", name, cppFloat(val).c_str());
        out += line;
    };
    auto i = [&](const char* type, const char* name, long long val) {
        std::snprintf(line, sizeof(line), "    %-5s %-15s = %lld;\n", type, name, val);
        out += line;
    };

    out += "// ---- TerrainParams (src/Terrain.h) ----\n";
    std::snprintf(line, sizeof(line), "    uint32_t seed        = %uu;\n", t.seed);
    out += line;
    i("int", "resolution", t.resolution);
    f("size", t.size);
    f("heightScale", t.heightScale);
    f("noiseScale", t.noiseScale);
    i("int", "octaves", t.octaves);
    f("persistence", t.persistence);
    f("lacunarity", t.lacunarity);
    f("redistribution", t.redistribution);
    f("waterLevel", t.waterLevel);
    std::snprintf(line, sizeof(line), "    glm::vec2 offset     {%s, %s};\n",
                  cppFloat(t.offset.x).c_str(), cppFloat(t.offset.y).c_str());
    out += line;

    f("islandMaxArea", t.islandMaxArea);

    out += "\n// ---- VegetationParams (src/Vegetation.h) ----\n";
    out += std::string("    bool  enabled         = ") + (v.enabled ? "true" : "false") + ";\n";
    f("forestCoverage", v.forestCoverage);
    f("forestScale", v.forestScale);
    f("forestEdge", v.forestEdge);
    f("clearings", v.clearings);
    f("forestDensity", v.forestDensity);
    f("openTreeDensity", v.openTreeDensity);
    f("coniferShare", v.coniferShare);
    f("bushDensity", v.bushDensity);
    f("flowerDensity", v.flowerDensity);
    f("grassDensity", v.grassDensity);
    f("rockDensity", v.rockDensity);
    f("sway", v.sway);
    f("palmDensity", v.palmDensity);
    f("shellDensity", v.shellDensity);
    f("crabDensity", v.crabDensity);
    f("deerDensity", v.deerDensity);

    out += "\n// ---- View (src/main.cpp) ----\n";
    f("fogDensity", fog);
    f("waterClarity", clarity);
    f("sunAzimuth", sunAz);
    f("sunElevation", sunEl);
    f("tideAmount", tide);
    f("waveAmount", waves);
    f("foamAmount", foam);
    f("swellAmount", swell);
    f("chopAmount", chop);
    std::snprintf(line, sizeof(line), "    int   sunStyle        = %d;\n", sunStyle);
    out += line;
    f("sunSize", sunSize);
    out += std::string("    bool  shadowsOn       = ") + (shadows ? "true" : "false") + ";\n";
    f("shadowRange", shadowRange);

    // Escape a string for a C++ literal.
    auto str = [](const char* s) {
        std::string r;
        for (; *s; ++s) { if (*s == '\\' || *s == '"') r += '\\'; r += *s; }
        return r;
    };
    auto b = [&](const char* name, bool val) {
        std::snprintf(line, sizeof(line), "    bool  %-15s = %s;\n", name, val ? "true" : "false");
        out += line;
    };
    auto v3 = [&](const char* name, const glm::vec3& c) {
        std::snprintf(line, sizeof(line), "    glm::vec3 %s{%s, %s, %s};\n", name,
                      cppFloat(c.x).c_str(), cppFloat(c.y).c_str(), cppFloat(c.z).c_str());
        out += line;
    };
    out += "\n// ---- AsciiSettings (src/AsciiPass.h) ----\n";
    std::snprintf(line, sizeof(line), "    int   %-15s = %d;\n", "mode", a.mode);
    out += line;
    f("cellSize", a.cellSize);
    f("exposure", a.exposure);
    f("gamma", a.gamma);
    f("squareAt", a.squareAt);
    f("blankBelow", a.blankBelow);
    b("blockTop", a.blockTop);
    f("blockSize", a.blockSize);
    out += "    char  ramp[64]        = \"" + str(a.ramp) + "\";\n";
    b("colorGlyphs", a.colorGlyphs);
    f("voteTol", a.voteTol);
    b("edges", a.edges);
    f("edgeThreshold", a.edgeThreshold);
    f("edgeMinFrac", a.edgeMinFrac);
    f("edgeMaxDist", a.edgeMaxDist);
    out += "    char  edgeChars[5]    = \"" + str(a.edgeChars) + "\";\n";
    v3("fg", a.fg);
    v3("bg", a.bg);
    f("bgDim", a.bgDim);
    f("contrast", a.contrast);
    f("glyphSat", a.glyphSat);
    f("hueShift", a.hueShift);
    f("hueJitter", a.hueJitter);
    return out;
}

// Temporary orbit camera until the first-person controller exists.
struct OrbitCamera {
    glm::vec3 target{0.0f};
    float yaw = 0.8f, pitch = 0.6f, distance = 220.0f;

    glm::vec3 position() const {
        return target + distance * glm::vec3(std::cos(pitch) * std::cos(yaw),
                                             std::sin(pitch),
                                             std::cos(pitch) * std::sin(yaw));
    }
    glm::mat4 view() const { return glm::lookAt(position(), target, glm::vec3(0, 1, 0)); }
};

void glfwErrorCallback(int code, const char* desc) {
    std::fprintf(stderr, "GLFW error %d: %s\n", code, desc);
}

// Uniforms shared by every lit shader.
void setSceneUniforms(const Shader& s, const glm::mat4& viewProj, const glm::vec3& lightDir,
                      const glm::vec3& camPos, const glm::vec3& sky, float fog) {
    s.use();
    s.set("uViewProj", viewProj);
    s.set("uLightDir", lightDir);
    s.set("uCameraPos", camPos);
    s.set("uSkyColor", sky);
    s.set("uFogDensity", fog);
}

// Shadow-map uniforms shared by every lit shader (shadow map is bound to unit 1).
void setShadowUniforms(const Shader& s, const glm::mat4& lightViewProj, bool on, float texelWorld) {
    s.set("uShadowMap", 1);
    s.set("uLightViewProj", lightViewProj);
    s.set("uShadowOn", on ? 1.0f : 0.0f);
    s.set("uShadowTexel", texelWorld);
}

// Directional-light shadow map: a depth texture rendered from the sun.
struct ShadowMap {
    static constexpr int kSize = 4096;
    GLuint fbo = 0, tex = 0;

    bool create() {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kSize, kSize, 0,
                     GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);   // + compare = HW PCF
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glBindTexture(GL_TEXTURE_2D, 0);

        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, tex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return ok;
    }
    void destroy() {
        if (fbo) glDeleteFramebuffers(1, &fbo);
        if (tex) glDeleteTextures(1, &tex);
    }

    // Orthographic light camera covering a square of half-size `radius` around `center`.
    // Snapped to whole texels so shadows don't shimmer as the camera moves.
    static glm::mat4 lightViewProj(const glm::vec3& lightDir, const glm::vec3& center, float radius) {
        glm::vec3 L = glm::normalize(lightDir);
        glm::vec3 up = std::abs(L.y) > 0.99f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
        glm::mat4 view = glm::lookAt(center + L * 800.0f, center, up);
        glm::mat4 proj = glm::ortho(-radius, radius, -radius, radius, 1.0f, 1600.0f);
        glm::vec4 o = proj * view * glm::vec4(0, 0, 0, 1);
        o *= kSize * 0.5f;
        glm::vec2 off = (glm::round(glm::vec2(o)) - glm::vec2(o)) * (2.0f / kSize);
        proj[3][0] += off.x;
        proj[3][1] += off.y;
        return proj * view;
    }
};

} // namespace

int main() {
    glfwSetErrorCallback(glfwErrorCallback);
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE); // required on macOS

    GLFWwindow* window = glfwCreateWindow(1280, 800, "ASCII Shader", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) {
        std::fprintf(stderr, "Failed to load OpenGL\n");
        return 1;
    }
    std::printf("OpenGL %s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)));

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    {
        // UI font: the same Cousine the glyphs use (embedded at build time).
        extern const unsigned char kAsciiFontTtf[];
        extern const unsigned int kAsciiFontTtfSize;
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kAsciiFontTtf),
                                                   static_cast<int>(kAsciiFontTtfSize), 15.0f, &cfg);
        ImGuiStyle& st = ImGui::GetStyle();
        st.FrameRounding = 4.0f;
        st.GrabRounding = 4.0f;
        st.WindowRounding = 6.0f;
        st.Colors[ImGuiCol_Button]        = ImVec4(0.18f, 0.32f, 0.24f, 1.0f);
        st.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.48f, 0.34f, 1.0f);
        st.Colors[ImGuiCol_ButtonActive]  = ImVec4(0.32f, 0.58f, 0.40f, 1.0f);
    }

    {
        Shader terrainShader(shaders::kTerrainVS, shaders::kTerrainFS);
        Shader vegShader(shaders::kVegetationVS, shaders::kVegetationFS);
        Shader waterShader(shaders::kWaterVS, shaders::kWaterFS);
        Shader skyShader(shaders::kSkyVS, shaders::kSkyFS);
        // Depth-only versions for the shadow pass (same vertex shaders, so wind/tilt match).
        Shader terrainDepthShader(shaders::kTerrainVS, shaders::kDepthFS);
        Shader vegDepthShader(shaders::kVegetationVS, shaders::kDepthFS);
        ShadowMap shadowMap;
        if (!shadowMap.create()) std::fprintf(stderr, "Shadow map framebuffer incomplete\n");
        AsciiPass ascii;
        GLuint skyVao = 0;                  // core profile needs a VAO bound to draw
        glGenVertexArrays(1, &skyVao);

        // Saved preferences and defaults (factory values if the files don't exist yet).
        AppSettings app;
        loadIni(Menu::kSettingsFile, describe(app));
        SceneParams defaults;
        loadIni(Menu::kDefaultsFile, describe(defaults));
        SceneParams cur = defaults;     // what the scene is using right now
        TerrainParams& params = cur.terrain;
        VegetationParams& vparams = cur.veg;
        AsciiSettings& asciiSettings = cur.ascii;
        Menu menu;
        bool started = false;           // left the title menu at least once

        Terrain terrain;
        Vegetation vegetation;
        terrain.generate(params);
        vegetation.generate(terrain, vparams);

        OrbitCamera cam;
        bool  autoRegen = true;
        bool  wireframe = false;
        ViewParams& vw = cur.view;
        float& fogDensity = vw.fogDensity;
        float& waterClarity = vw.waterClarity;
        float& tideAmount = vw.tideAmount;
        float& waveAmount = vw.waveAmount;
        float& foamAmount = vw.foamAmount;
        int&   sunStyle = vw.sunStyle;
        float& sunSize = vw.sunSize;
        float& swellAmount = vw.swellAmount;
        float& chopAmount = vw.chopAmount;
        bool&  shadowsOn = vw.shadowsOn;
        float& shadowRange = vw.shadowRange;
        float& sunAzimuth = vw.sunAzimuth;
        float& sunElevation = vw.sunElevation;
        double copiedUntil = 0.0;   // show "Copied!" until this time
        const glm::vec3 sky(0.70f, 0.82f, 0.94f);      // horizon color (also fog)
        const glm::vec3 zenith(0.36f, 0.58f, 0.88f);
        std::mt19937 seedRng(std::random_device{}());

        // --- Walk mode ---
        Player player;
        bool walking = false;
        bool walkMenu = false;   // walk mode with the cursor freed for the menu (Tab)
        // Capture the mouse for looking around, or free it for the menu.
        auto setMouseCaptured = [&](bool captured) {
            glfwSetInputMode(window, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            if (captured) {
                if (glfwRawMouseMotionSupported())
                    glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
                player.resetMouse(window);
                ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
            } else {
                ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
            }
        };
        // Where to drop in: near a random tree, ~12 m from a random deer (facing it),
        // or on a random spot of dry land on an island.
        enum class Drop { Forest, Deer, Island };
        auto enterWalk = [&](Drop where = Drop::Forest) {
            std::uniform_real_distribution<float> unit(0.0f, 1.0f);
            float x = 0.0f, z = 0.0f;
            float yaw = unit(seedRng) * 6.283f;
            if (where == Drop::Island) {
                const float half = terrain.params().size * 0.5f;
                for (int tries = 0; tries < 4000; ++tries) {
                    float px = (unit(seedRng) * 2.0f - 1.0f) * half;
                    float pz = (unit(seedRng) * 2.0f - 1.0f) * half;
                    if (terrain.isIsland(px, pz) && terrain.heightAt(px, pz) > terrain.waterHeight() + 0.3f) {
                        x = px;
                        z = pz;
                        break;
                    }
                }
            } else {
                std::vector<glm::vec3> deer;
                if (where == Drop::Deer) deer = vegetation.deerPositions();
                const std::vector<glm::vec3>& spots = where == Drop::Deer ? deer : vegetation.treePositions();
                const float dist = where == Drop::Deer ? 12.0f : 4.0f;
                if (!spots.empty()) {
                    glm::vec3 t = spots[seedRng() % spots.size()];
                    x = t.x - std::cos(yaw) * dist;
                    z = t.z - std::sin(yaw) * dist;
                }
            }
            player.spawn(terrain, x, z, yaw);
            setMouseCaptured(true);
            walking = true;
            walkMenu = false;
        };
        auto exitWalk = [&]() {
            setMouseCaptured(false);
            walking = false;
            walkMenu = false;
        };

        // --- App settings: push them into the window, player and UI ---
        int winX = 100, winY = 100, winW = 1280, winH = 800;   // restored when leaving fullscreen
        bool isFullscreen = false;
        auto applySettings = [&]() {
            if (app.fullscreen != isFullscreen) {
                if (app.fullscreen) {
                    glfwGetWindowPos(window, &winX, &winY);
                    glfwGetWindowSize(window, &winW, &winH);
                    GLFWmonitor* mon = glfwGetPrimaryMonitor();
                    const GLFWvidmode* vm = mon ? glfwGetVideoMode(mon) : nullptr;
                    if (vm) glfwSetWindowMonitor(window, mon, 0, 0, vm->width, vm->height, vm->refreshRate);
                } else {
                    glfwSetWindowMonitor(window, nullptr, winX, winY, winW, winH, 0);
                }
                isFullscreen = app.fullscreen;
            }
            glfwSwapInterval(app.vsync ? 1 : 0);
            ImGui::GetStyle().FontScaleMain = app.uiScale;
            player.sensitivity = 0.0025f * app.mouseSens;
            player.invertY = app.invertY;
            player.walkSpeed = app.walkSpeed;
            player.sprintSpeed = app.sprintSpeed;
        };
        applySettings();
        // Open or close the menu; in walk mode the cursor is freed while it's up.
        auto closeMenu = [&]() {
            menu.screen = Menu::Screen::None;
            started = true;
            if (walking) setMouseCaptured(!walkMenu);
        };
        auto openMenu = [&](Menu::Screen s) {
            menu.show(s);
            if (walking) setMouseCaptured(false);
        };

        glEnable(GL_DEPTH_TEST);
        double lastTime = glfwGetTime();

        while (!glfwWindowShouldClose(window)) {
            glfwPollEvents();
            double now = glfwGetTime();
            float dt = std::min(static_cast<float>(now - lastTime), 0.05f);
            lastTime = now;

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            ImGuiIO& io = ImGui::GetIO();

            const bool menuOpen = menu.open();
            const bool keysFree = !io.WantTextInput && !menuOpen;

            // --- Mode keys: F toggles walk mode; Esc opens the menu (the menu handles Esc itself) ---
            if (keysFree && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                if (walking) exitWalk(); else enterWalk();
            }
            // M cycles render mode: ASCII only -> full color -> off.
            if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_M, false))
                asciiSettings.mode = (asciiSettings.mode + 1) % 3;
            // H hides/shows the parameter panel.
            if (keysFree && ImGui::IsKeyPressed(ImGuiKey_H, false)) {
                app.showPanel = !app.showPanel;
                saveIni(Menu::kSettingsFile, describe(app), "ASCII Shader settings");
            }
            // Tab (walk mode): free the cursor to use the panel, Tab again to look around.
            if (walking && keysFree && ImGui::IsKeyPressed(ImGuiKey_Tab, false)) {
                walkMenu = !walkMenu;
                if (walkMenu) app.showPanel = true;
                setMouseCaptured(!walkMenu);
            }
            if (keysFree && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) openMenu(Menu::Screen::Main);

            // --- Camera input ---
            const float orbitSens = 0.005f * app.mouseSens;
            if (walking) {
                player.update(window, terrain, vegetation.colliders(), dt, keysFree, !walkMenu && !menuOpen);
            } else if (menuOpen && !started) {
                cam.yaw += dt * 0.04f;   // slow turntable behind the title menu
            } else if (!io.WantCaptureMouse && !menuOpen) {
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    cam.yaw   += io.MouseDelta.x * orbitSens;
                    cam.pitch += io.MouseDelta.y * orbitSens * (app.invertY ? -1.0f : 1.0f);
                    cam.pitch = std::clamp(cam.pitch, 0.05f, 1.5f);
                }
                cam.distance *= std::pow(0.9f, io.MouseWheel);
                cam.distance = std::clamp(cam.distance, 10.0f, 2000.0f);
            }
            if (!walking) {
                // WASD pans the orbit target across the ground, relative to the view.
                if (!io.WantCaptureKeyboard && !menuOpen) {
                    glm::vec3 fwd(-std::cos(cam.yaw), 0.0f, -std::sin(cam.yaw)); // toward target
                    glm::vec3 right(-fwd.z, 0.0f, fwd.x);
                    glm::vec3 move(0.0f);
                    if (ImGui::IsKeyDown(ImGuiKey_W)) move += fwd;
                    if (ImGui::IsKeyDown(ImGuiKey_S)) move -= fwd;
                    if (ImGui::IsKeyDown(ImGuiKey_D)) move += right;
                    if (ImGui::IsKeyDown(ImGuiKey_A)) move -= right;
                    if (glm::dot(move, move) > 0.0f) {
                        float speed = cam.distance * (io.KeyShift ? 1.5f : 0.6f); // units/s
                        cam.target += glm::normalize(move) * speed * dt;
                        float lim = terrain.params().size * 0.5f;
                        cam.target.x = std::clamp(cam.target.x, -lim, lim);
                        cam.target.z = std::clamp(cam.target.z, -lim, lim);
                    }
                }
                // Ease the target's height onto the terrain so it never sinks into hills.
                float groundY = terrain.heightAt(cam.target.x, cam.target.z);
                cam.target.y += (groundY - cam.target.y) * std::min(1.0f, dt * 5.0f);
            }

            // Crabs flee from the walking player; in orbit mode nobody is nearby.
            vegetation.update(dt, terrain, walking ? player.eyePosition() : glm::vec3(1e6f));

            // --- Terrain panel ---
            bool terrainChanged = false, vegChanged = false;
            const bool panelVisible = app.showPanel && !menuOpen;
            ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(400, 0), ImGuiCond_FirstUseEver);
            if (panelVisible) ImGui::Begin("Terrain  (H to hide, Esc for menu)");
            bool regenClicked = false;
            if (panelVisible) {

                if (walking) {
                    ImGui::TextColored(ImVec4(0.6f, 1.0f, 0.6f, 1.0f), "Walking  (F to leave)");
                    ImGui::TextDisabled("WASD move  Mouse look  Space jump  E super jump  Shift sprint");
                    ImGui::TextDisabled(walkMenu ? "Tab: back to mouse look" : "Tab: use this menu");
                } else {
                    if (ImGui::Button("Drop in forest (F)")) enterWalk();
                    ImGui::SameLine();
                    if (ImGui::Button("Drop near deer")) enterWalk(Drop::Deer);
                    ImGui::SameLine();
                    ImGui::BeginDisabled(terrain.islandCount() == 0);
                    if (ImGui::Button("Drop on island")) enterWalk(Drop::Island);
                    ImGui::EndDisabled();
                }
                ImGui::Separator();

                if (ImGui::CollapsingHeader("ASCII", ImGuiTreeNodeFlags_DefaultOpen)) {
                    ImGui::Combo("Mode (M)", &asciiSettings.mode, "Off\0ASCII only\0Full color\0");
                    ui::SliderFloat("Cell size", &asciiSettings.cellSize, 4.0f, 32.0f, "%.0f pt");
                    ui::SliderFloat("Exposure", &asciiSettings.exposure, 0.2f, 4.0f);
                    ui::SliderFloat("Gamma", &asciiSettings.gamma, 0.3f, 3.0f);
                    ImGui::InputText("Ramp (first = blank)", asciiSettings.ramp, sizeof(asciiSettings.ramp));
                    if (asciiSettings.mode != 2) ImGui::Checkbox("Square for brightest", &asciiSettings.blockTop);
                    if (asciiSettings.blockTop && asciiSettings.mode != 2) {
                        ui::SliderFloat("Square size", &asciiSettings.blockSize, 0.3f, 1.0f);
                        ui::SliderFloat("Square above", &asciiSettings.squareAt, 0.3f, 1.0f);
                    }
                    ui::SliderFloat("Blank below", &asciiSettings.blankBelow, 0.0f, 0.2f, "%.3f");
                    if (asciiSettings.mode == 2) {
                        ui::SliderFloat("Background", &asciiSettings.bgDim, 0.0f, 1.0f);
                        ui::SliderFloat("Glyph contrast", &asciiSettings.contrast, 0.0f, 1.0f);
                    ui::SliderFloat("Glyph saturation", &asciiSettings.glyphSat, 0.0f, 4.0f, "%.2f");
                    ui::SliderFloat("Glyph hue shift", &asciiSettings.hueShift, -180.0f, 180.0f, "%.0f deg");
                    ui::SliderFloat("Glyph hue jitter", &asciiSettings.hueJitter, 0.0f, 90.0f, "%.0f deg");
                    } else {
                        ImGui::Checkbox("Colored glyphs", &asciiSettings.colorGlyphs);
                        if (!asciiSettings.colorGlyphs) ImGui::ColorEdit3("Glyph color", &asciiSettings.fg.x);
                        ImGui::ColorEdit3("Background", &asciiSettings.bg.x);
                    }
                    ui::SliderFloat("Color vote tolerance", &asciiSettings.voteTol, 0.01f, 0.5f);
                    ImGui::Checkbox("Edge glyphs", &asciiSettings.edges);
                    if (asciiSettings.edges) {
                        ui::SliderFloat("Edge threshold", &asciiSettings.edgeThreshold, 0.005f, 2.0f, "%.3f", ImGuiSliderFlags_Logarithmic);
                        ui::SliderFloat("Edge coverage", &asciiSettings.edgeMinFrac, 0.01f, 0.5f);
                        ui::SliderFloat("Edge max distance", &asciiSettings.edgeMaxDist, 5.0f, 2000.0f, "%.0f m", ImGuiSliderFlags_Logarithmic);
                        ImGui::InputText("Edge chars | \\ _ /", asciiSettings.edgeChars, sizeof(asciiSettings.edgeChars));
                    }
                    if (asciiSettings.mode != 0) ImGui::Text("Grid: %d x %d cells", ascii.cols(), ascii.rows());
                }
                ImGui::Separator();

                terrainChanged |= ImGui::InputScalar("Seed", ImGuiDataType_U32, &params.seed);
                ImGui::SameLine();
                if (ImGui::Button("Random")) { params.seed = seedRng(); terrainChanged = true; }

                if (ImGui::CollapsingHeader("Shape", ImGuiTreeNodeFlags_DefaultOpen)) {
                    terrainChanged |= ui::SliderFloat("Noise scale", &params.noiseScale, 0.001f, 0.05f, "%.4f", ImGuiSliderFlags_Logarithmic);
                    terrainChanged |= ui::SliderInt("Octaves", &params.octaves, 1, 10);
                    terrainChanged |= ui::SliderFloat("Persistence", &params.persistence, 0.1f, 0.9f);
                    terrainChanged |= ui::SliderFloat("Lacunarity", &params.lacunarity, 1.5f, 3.5f);
                    terrainChanged |= ui::SliderFloat("Redistribution", &params.redistribution, 0.5f, 4.0f);
                    terrainChanged |= ui::SliderFloat("Height scale", &params.heightScale, 1.0f, 150.0f);
                    terrainChanged |= ui::SliderFloat("Water level", &params.waterLevel, -1.0f, 1.0f);
                    terrainChanged |= ImGui::DragFloat2("Offset", &params.offset.x, 1.0f);
                }
                if (ImGui::CollapsingHeader("Vegetation", ImGuiTreeNodeFlags_DefaultOpen)) {
                    vegChanged |= ImGui::Checkbox("Enabled", &vparams.enabled);
                    ImGui::SeparatorText("Forests");
                    vegChanged |= ui::SliderFloat("Coverage", &vparams.forestCoverage, 0.0f, 1.0f);
                    vegChanged |= ui::SliderFloat("Patch scale", &vparams.forestScale, 0.002f, 0.05f, "%.4f", ImGuiSliderFlags_Logarithmic);
                    vegChanged |= ui::SliderFloat("Edge softness", &vparams.forestEdge, 0.0f, 1.0f);
                    vegChanged |= ui::SliderFloat("Clearings", &vparams.clearings, 0.0f, 0.8f);
                    vegChanged |= ui::SliderFloat("Forest density", &vparams.forestDensity, 0.0f, 2.0f);
                    vegChanged |= ui::SliderFloat("Open-land trees", &vparams.openTreeDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Conifer share", &vparams.coniferShare, 0.0f, 1.0f);
                    ImGui::SeparatorText("Ground cover");
                    vegChanged |= ui::SliderFloat("Bushes", &vparams.bushDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Flowers", &vparams.flowerDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Grass", &vparams.grassDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Rocks", &vparams.rockDensity, 0.0f, 3.0f);
                    ui::SliderFloat("Wind", &vparams.sway, 0.0f, 3.0f);
                }
                if (ImGui::CollapsingHeader("Islands", ImGuiTreeNodeFlags_DefaultOpen)) {
                    ImGui::Text("Islands detected: %d", terrain.islandCount());
                    terrainChanged |= ui::SliderFloat("Max island area", &params.islandMaxArea, 200.0f, 50000.0f, "%.0f m2", ImGuiSliderFlags_Logarithmic);
                    vegChanged |= ui::SliderFloat("Palms", &vparams.palmDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Shells", &vparams.shellDensity, 0.0f, 3.0f);
                }
                if (ImGui::CollapsingHeader("Wildlife", ImGuiTreeNodeFlags_DefaultOpen)) {
                    vegChanged |= ui::SliderFloat("Deer herds", &vparams.deerDensity, 0.0f, 3.0f);
                    vegChanged |= ui::SliderFloat("Crabs (islands)", &vparams.crabDensity, 0.0f, 3.0f);
                }
                if (ImGui::CollapsingHeader("Mesh")) {
                    terrainChanged |= ui::SliderInt("Resolution", &params.resolution, 16, 1024);
                    terrainChanged |= ui::SliderFloat("Size", &params.size, 50.0f, 1000.0f);
                }
                if (ImGui::CollapsingHeader("View")) {
                    ImGui::Checkbox("Wireframe", &wireframe);
                    ImGui::Checkbox("Shadows", &shadowsOn);
                    ui::SliderFloat("Shadow range", &shadowRange, 30.0f, 400.0f, "%.0f m");
                    ui::SliderFloat("Fog density", &fogDensity, 0.0f, 0.01f, "%.4f");
                    ui::SliderFloat("Water clarity", &waterClarity, 0.0f, 1.0f);
                    ui::SliderFloat("Tide", &tideAmount, 0.0f, 3.0f, "%.2f m");
                    ui::SliderFloat("Waves", &waveAmount, 0.0f, 1.0f, "%.2f m");
                    ui::SliderFloat("Foam", &foamAmount, 0.0f, 2.0f);
                    ui::SliderFloat("Ocean swell", &swellAmount, 1.0f, 8.0f);
                    ui::SliderFloat("Choppiness", &chopAmount, 0.0f, 2.0f);
                    ui::SliderFloat("Sun azimuth", &sunAzimuth, 0.0f, 6.283f);
                    ui::SliderFloat("Sun elevation", &sunElevation, 0.05f, 1.57f);
                    ImGui::Combo("Sun style", &sunStyle, "Cartoon\0Realistic\0");
                    ui::SliderFloat("Sun size", &sunSize, 0.01f, 0.2f);
                }

                ImGui::Separator();
                ImGui::Checkbox("Auto regenerate", &autoRegen);
                ImGui::SameLine();
                regenClicked = ImGui::Button("Generate");
                if (ImGui::Button("Reset params")) {
                    cur = defaults;   // your saved defaults (Esc > Change defaults)
                    terrainChanged = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("Copy params")) {
                    ImGui::SetClipboardText(paramsAsCode(params, vparams, fogDensity, waterClarity,
                                                         sunAzimuth, sunElevation, tideAmount,
                                                         waveAmount, foamAmount, swellAmount, chopAmount,
                                                         sunStyle, sunSize, shadowsOn, shadowRange,
                                                         asciiSettings).c_str());
                    copiedUntil = glfwGetTime() + 2.0;
                }
                if (glfwGetTime() < copiedUntil) {
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(0.6f, 1.0f, 0.6f, 1.0f), "Copied!");
                }

                ImGui::Text("%zu terrain triangles | %.0f FPS", terrain.triangleCount(), io.Framerate);
                for (int k = 0; k < Vegetation::KindCount; ++k) {
                    auto kind = static_cast<Vegetation::Kind>(k);
                    ImGui::Text("%s: %zu", Vegetation::kindName(kind), vegetation.instanceCount(kind));
                    if (k % 3 != 2) ImGui::SameLine();
                }
                if (!walking) ImGui::TextDisabled("Drag: orbit  WASD: pan  Scroll: zoom  F: walk  Esc: menu");
                ImGui::End();
            }

            // --- Menu screens (title / pause, Settings, Change defaults) ---
            if (menuOpen) {
                Menu::Actions act = menu.draw(app, defaults, cur, started, walking, terrain.islandCount() > 0);
                if (act.settingsChanged) applySettings();
                if (act.applyToScene) {
                    cur = menu.draft();
                    terrainChanged = true;
                }
                if (act.quit) glfwSetWindowShouldClose(window, GLFW_TRUE);
                if (act.leaveWalk) exitWalk();
                if (act.dropForest) enterWalk(Drop::Forest);
                if (act.dropDeer) enterWalk(Drop::Deer);
                if (act.dropIsland) enterWalk(Drop::Island);
                if (!menu.open()) closeMenu();
            }

            if (walking && !menu.open()) {
                const float cooldown = player.leapCooldownRemaining();
                const bool ready = cooldown <= 0.0f;
                char label[64];
                if (ready)
                    std::snprintf(label, sizeof(label), "SUPER JUMP [E]  READY");
                else
                    std::snprintf(label, sizeof(label), "SUPER JUMP [E]  %.1fs", cooldown);

                ImGuiViewport* viewport = ImGui::GetMainViewport();
                ImDrawList* draw = ImGui::GetForegroundDrawList();
                const float fontSize = ImGui::GetFontSize();
                const ImVec2 labelSize = ImGui::CalcTextSize(label);
                const float width = std::max(labelSize.x, fontSize * 12.0f) + fontSize * 1.6f;
                const float height = fontSize * 3.2f;
                const ImVec2 min(viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f,
                                 viewport->WorkPos.y + viewport->WorkSize.y - height - fontSize);
                const ImVec2 max(min.x + width, min.y + height);
                draw->AddRectFilled(min, max, IM_COL32(10, 14, 12, 210), 4.0f);
                const ImU32 color = ready ? IM_COL32(145, 245, 160, 255) : IM_COL32(220, 220, 190, 255);
                draw->AddText(ImVec2(min.x + fontSize * 0.8f, min.y + fontSize * 0.45f), color, label);
                const float meterPadding = fontSize * 0.8f;
                const float meterY = min.y + fontSize * 1.75f;
                const float meterWidth = width - meterPadding * 2.0f;
                const float progress = ready ? 1.0f : 1.0f - cooldown / 3.0f;
                const float glyphWidth = ImGui::CalcTextSize("#").x;
                const int barCells = std::max(1, static_cast<int>(meterWidth / glyphWidth) - 1);
                const int filledCells = static_cast<int>(barCells * progress);
                const std::string meter = "[" + std::string(filledCells, '#') +
                    std::string(barCells - filledCells, '.') + "]";
                const float meterTextWidth = ImGui::CalcTextSize(meter.c_str()).x;
                draw->AddText(ImVec2(min.x + (width - meterTextWidth) * 0.5f, meterY), color, meter.c_str());
            }

            if (regenClicked || (autoRegen && terrainChanged)) terrain.generate(params);
            if (regenClicked || (autoRegen && (terrainChanged || vegChanged)))
                vegetation.generate(terrain, vparams);

            // --- Render ---
            int fbw, fbh;
            glfwGetFramebufferSize(window, &fbw, &fbh);
            glViewport(0, 0, fbw, fbh);
            glClearColor(sky.r, sky.g, sky.b, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const bool asciiOn = asciiSettings.mode != 0;

            if (fbw > 0 && fbh > 0) {
                const TerrainParams& tp = terrain.params();
                float nearZ = walking ? 0.1f : 0.5f;
                float fov   = walking ? app.walkFov : app.orbitFov;
                glm::mat4 proj = glm::perspective(glm::radians(fov),
                                                  static_cast<float>(fbw) / fbh, nearZ, 3000.0f);
                glm::vec3 eye = walking ? player.eyePosition() : cam.position();
                glm::mat4 viewProj = proj * (walking ? player.view() : cam.view());
                glm::vec3 lightDir(std::cos(sunElevation) * std::cos(sunAzimuth),
                                   std::sin(sunElevation),
                                   std::cos(sunElevation) * std::sin(sunAzimuth));

                // ---- Shadow pass: depth from the sun around the camera's focus ----
                glm::vec3 focus = walking ? player.eyePosition() : cam.target;
                float radius = walking ? shadowRange
                                       : std::clamp(cam.distance * 0.9f, 40.0f, std::max(shadowRange, 400.0f));
                glm::mat4 lightVP = ShadowMap::lightViewProj(lightDir, focus, radius);
                float texelWorld = 2.0f * radius / ShadowMap::kSize;
                if (shadowsOn) {
                    glBindFramebuffer(GL_FRAMEBUFFER, shadowMap.fbo);
                    glViewport(0, 0, ShadowMap::kSize, ShadowMap::kSize);
                    glClear(GL_DEPTH_BUFFER_BIT);
                    glEnable(GL_POLYGON_OFFSET_FILL);
                    glPolygonOffset(2.0f, 4.0f);
                    terrainDepthShader.use();
                    terrainDepthShader.set("uViewProj", lightVP);
                    terrain.draw();
                    vegDepthShader.use();
                    vegDepthShader.set("uViewProj", lightVP);
                    vegDepthShader.set("uTime", static_cast<float>(glfwGetTime()));
                    vegetation.draw(vegDepthShader, vparams.sway);
                    glDisable(GL_POLYGON_OFFSET_FILL);
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    glViewport(0, 0, fbw, fbh);
                }
                // ASCII modes draw the scene offscreen first, then turn it into glyphs.
                if (asciiOn) {
                    ascii.beginScene(fbw, fbh);
                    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                }
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, shadowMap.tex);
                glActiveTexture(GL_TEXTURE0);

                // Sky first: behind everything, no depth writes.
                glDepthMask(GL_FALSE);
                glDisable(GL_DEPTH_TEST);
                skyShader.use();
                skyShader.set("uInvViewProj", glm::inverse(viewProj));
                skyShader.set("uCameraPos", eye);
                skyShader.set("uSunDir", lightDir);
                skyShader.set("uHorizon", sky);
                skyShader.set("uZenith", zenith);
                skyShader.set("uSunSize", sunSize);
                skyShader.set("uSunStyle", sunStyle);
                skyShader.set("uTime", static_cast<float>(glfwGetTime()));
                glBindVertexArray(skyVao);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                glBindVertexArray(0);
                glEnable(GL_DEPTH_TEST);
                glDepthMask(GL_TRUE);

                glPolygonMode(GL_FRONT_AND_BACK, wireframe ? GL_LINE : GL_FILL);

                setSceneUniforms(terrainShader, viewProj, lightDir, eye, sky, fogDensity);
                setShadowUniforms(terrainShader, lightVP, shadowsOn, texelWorld);
                terrainShader.set("uHeightScale", tp.heightScale);
                terrainShader.set("uWaterLevel", terrain.waterHeight());
                terrainShader.set("uTime", static_cast<float>(glfwGetTime()));
                terrainShader.set("uTide", tideAmount);
                terrainShader.set("uWave", waveAmount);
                terrain.draw();

                setSceneUniforms(vegShader, viewProj, lightDir, eye, sky, fogDensity);
                setShadowUniforms(vegShader, lightVP, shadowsOn, texelWorld);
                vegShader.set("uTime", static_cast<float>(glfwGetTime()));
                vegetation.draw(vegShader, vparams.sway);

                // Water last: blended over the seabed, no depth writes.
                setSceneUniforms(waterShader, viewProj, lightDir, eye, sky, fogDensity);
                setShadowUniforms(waterShader, lightVP, shadowsOn, texelWorld);
                waterShader.set("uWaterColor", glm::vec3(0.10f, 0.30f, 0.52f));
                waterShader.set("uWaterAlpha", 1.0f - waterClarity);
                waterShader.set("uTime", static_cast<float>(glfwGetTime()));
                waterShader.set("uTide", tideAmount);
                waterShader.set("uWave", waveAmount);
                waterShader.set("uFoam", foamAmount);
                waterShader.set("uSwell", swellAmount);
                waterShader.set("uChop", chopAmount);
                waterShader.set("uHeightTex", 0);
                waterShader.set("uTerrainSize", tp.size);
                waterShader.set("uGridN", static_cast<float>(std::max(2, tp.resolution)));
                terrain.bindHeightTexture(0);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                terrain.drawWater();
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);

                glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

                if (asciiOn) {
                    int winW, winH;
                    glfwGetWindowSize(window, &winW, &winH);
                    float pxPerPoint = winW > 0 ? static_cast<float>(fbw) / winW : 1.0f;
                    ascii.draw(asciiSettings, fbw, fbh, pxPerPoint, nearZ, 3000.0f);
                }
            }

            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(window);
            limitFrameRate(app.maxFps);
        }
        saveIni(Menu::kSettingsFile, describe(app), "ASCII Shader settings");
        glDeleteVertexArrays(1, &skyVao);
        shadowMap.destroy();
    } // GL objects destroyed while the context is alive

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
