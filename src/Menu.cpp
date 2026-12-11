#include "Menu.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstring>

namespace {

const ImVec4 kAccent(0.55f, 0.95f, 0.65f, 1.0f);
const ImVec4 kDim(0.62f, 0.66f, 0.70f, 1.0f);
const ImVec4 kChanged(1.00f, 0.80f, 0.35f, 1.0f);

// Darken the scene behind the menu so text stays readable over busy glyphs.
void dimBackground(float alpha) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y),
        ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, alpha)));
}

// A centered, undecorated window of the given size (clamped to the screen).
// A size.y of 0 fits the height to the contents, so there's nothing to scroll.
bool beginCentered(const char* id, ImVec2 size) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float maxH = vp->WorkSize.y - 40.0f;
    size.x = std::min(size.x, vp->WorkSize.x - 40.0f);
    size.y = std::min(size.y, maxH);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (size.y <= 0.0f) ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, maxH));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28.0f, 22.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.08f, 0.94f));
    bool open = ImGui::Begin(id, nullptr, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return open;
}

void heading(const char* text, float size) {
    ImGui::PushFont(nullptr, size);
    ImGui::TextColored(kAccent, "%s", text);
    ImGui::PopFont();
}

// Text centered in the current window.
void centeredText(const char* text, const ImVec4& color, float size = 0.0f) {
    ImGui::PushFont(nullptr, size);
    float w = ImGui::CalcTextSize(text).x;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - w) * 0.5f);
    ImGui::TextColored(color, "%s", text);
    ImGui::PopFont();
}

bool bigButton(const char* label, float width, bool enabled = true) {
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginDisabled(!enabled);
    bool hit = ImGui::Button(label, ImVec2(width, ImGui::GetFontSize() * 2.3f));
    ImGui::EndDisabled();
    return hit;
}

const char* sectionTitle(const char* s) {
    if (!std::strcmp(s, "ascii"))      return "ASCII";
    if (!std::strcmp(s, "terrain"))    return "Terrain";
    if (!std::strcmp(s, "vegetation")) return "Vegetation & wildlife";
    if (!std::strcmp(s, "view"))       return "Water, sky & light";
    if (!std::strcmp(s, "display"))    return "Display";
    if (!std::strcmp(s, "controls"))   return "Controls";
    if (!std::strcmp(s, "camera"))     return "Camera";
    return s;
}

bool containsNoCase(const char* hay, const char* needle) {
    if (!*needle) return true;
    for (; *hay; ++hay) {
        const char *h = hay, *n = needle;
        while (*h && *n && std::tolower(static_cast<unsigned char>(*h)) == std::tolower(static_cast<unsigned char>(*n))) { ++h; ++n; }
        if (!*n) return true;
    }
    return false;
}

} // namespace

Menu::Actions Menu::draw(AppSettings& app, SceneParams& defaults, const SceneParams& current,
                         bool started, bool walking, bool hasIslands) {
    Actions a;
    if (!open()) return a;
    dimBackground(started ? 0.45f : 0.30f);

    // Esc steps back: sub-screen -> main menu -> close (once something's running).
    bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput;
    switch (screen) {
    case Screen::Main:
        a = drawMain(started, walking, hasIslands);
        if (esc && started) a.resume = true;
        break;
    case Screen::Settings:
        a = drawSettings(app);
        if (esc) { screen = Screen::Main; saveIni(kSettingsFile, describe(app), "ASCII Shader settings"); }
        break;
    case Screen::Defaults:
        a = drawDefaults(defaults, current);
        if (esc) screen = Screen::Main;
        break;
    case Screen::None: break;
    }
    if (a.resume || a.dropForest || a.dropDeer || a.dropIsland || a.leaveWalk) screen = Screen::None;
    return a;
}

Menu::Actions Menu::drawMain(bool started, bool walking, bool hasIslands) {
    Actions a;
    const float fs = ImGui::GetFontSize();
    const float bw = fs * 17.0f;
    const char* subtitle = "A procedurally generated wilderness drawn by ASCII characters";
    const float w = std::max(fs * 26.0f, ImGui::CalcTextSize(subtitle).x + 56.0f + fs * 2.0f);
    if (beginCentered("##main", ImVec2(w, 0.0f))) {
        ImGui::Dummy(ImVec2(0, fs * 0.4f));
        centeredText("ASCII World", kAccent, ImGui::GetStyle().FontSizeBase * 3.2f);
        centeredText(subtitle, kDim);
        ImGui::Dummy(ImVec2(0, fs * 1.2f));

        if (bigButton(started ? "Resume" : "Explore", bw)) a.resume = true;
        if (walking && bigButton("Back to orbit view", bw)) a.leaveWalk = true;
        ImGui::Dummy(ImVec2(0, fs * 0.3f));
        if (bigButton("Drop in forest", bw)) a.dropForest = true;
        if (bigButton("Drop near deer", bw)) a.dropDeer = true;
        if (bigButton("Drop on island", bw, hasIslands)) a.dropIsland = true;
        ImGui::Dummy(ImVec2(0, fs * 0.3f));
        if (bigButton("Settings", bw)) screen = Screen::Settings;
        if (bigButton("Change defaults", bw)) show(Screen::Defaults);
        if (bigButton("Quit", bw)) a.quit = true;

        ImGui::Dummy(ImVec2(0, fs * 0.6f));
        centeredText(started ? "Esc: resume   M: render mode   H: hide panel" : "Esc in the scene opens this menu", kDim);
    }
    ImGui::End();
    return a;
}

Menu::Actions Menu::drawSettings(AppSettings& app) {
    Actions a;
    const float fs = ImGui::GetFontSize();
    if (beginCentered("##settings", ImVec2(fs * 36.0f, fs * 30.0f))) {
        heading("Settings", ImGui::GetStyle().FontSizeBase * 1.8f);
        ImGui::TextColored(kDim, "Saved to %s", kSettingsFile);
        ImGui::Dummy(ImVec2(0, fs * 0.3f));

        ImGui::BeginChild("##list", ImVec2(0, -fs * 2.8f));
        ImGui::PushItemWidth(fs * 18.0f);
        const char* section = "";
        for (const Param& p : describe(app)) {
            if (std::strcmp(section, p.section) != 0) {
                section = p.section;
                ImGui::SeparatorText(sectionTitle(section));
            }
            a.settingsChanged |= editParam(p);
            if (p.ptr == &app.maxFps && app.maxFps == 0) {
                ImGui::SameLine();
                ImGui::TextColored(kDim, "(unlimited)");
            }
            if (p.ptr == &app.vsync && app.vsync) {
                ImGui::SameLine();
                ImGui::TextColored(kDim, "(also caps FPS at the display's refresh rate)");
            }
        }
        ImGui::PopItemWidth();
        ImGui::EndChild();

        ImGui::Separator();
        if (ImGui::Button("Back", ImVec2(fs * 7.0f, 0))) {
            screen = Screen::Main;
            saveIni(kSettingsFile, describe(app), "ASCII Shader settings");
        }
        ImGui::SameLine();
        if (ImGui::Button("Restore defaults", ImVec2(fs * 10.0f, 0))) {
            app = AppSettings{};
            a.settingsChanged = true;
        }
    }
    ImGui::End();
    return a;
}

void Menu::enterDefaults(const SceneParams& defaults) {
    draft_ = defaults;
    draftDirty_ = false;
    filter_[0] = 0;
    status_ = nullptr;
}

Menu::Actions Menu::drawDefaults(SceneParams& defaults, const SceneParams& current) {
    Actions a;
    // First frame on this screen: start the draft from the saved defaults.
    if (needDraft_) {
        enterDefaults(defaults);
        needDraft_ = false;
    }

    const float fs = ImGui::GetFontSize();
    static SceneParams factory;
    factory = SceneParams{};
    std::vector<Param> rows = describe(draft_);
    std::vector<Param> fac = describe(factory);

    if (beginCentered("##defaults", ImVec2(fs * 54.0f, fs * 44.0f))) {
        heading("Change defaults", ImGui::GetStyle().FontSizeBase * 1.8f);
        ImGui::TextColored(kDim, "The values the scene starts with and \"Reset params\" returns to. Saved to %s.",
                           kDefaultsFile);
        ImGui::Dummy(ImVec2(0, fs * 0.2f));
        ImGui::SetNextItemWidth(fs * 16.0f);
        ImGui::InputTextWithHint("##filter", "Search parameters", filter_, sizeof(filter_));
        int changedCount = 0;
        for (size_t i = 0; i < rows.size(); ++i) changedCount += !paramEqual(rows[i], fac[i]);
        ImGui::SameLine();
        ImGui::TextColored(changedCount ? kChanged : kDim, "%d of %zu differ from factory", changedCount, rows.size());

        ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH |
                             ImGuiTableFlags_SizingFixedFit;
        if (ImGui::BeginTable("##params", 3, tf, ImVec2(0, -fs * 2.8f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Parameter", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Factory", ImGuiTableColumnFlags_WidthFixed, fs * 9.0f);
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, fs * 4.0f);
            ImGui::TableHeadersRow();

            const char* section = "";
            for (size_t i = 0; i < rows.size(); ++i) {
                const Param& p = rows[i];
                if (!containsNoCase(p.label, filter_) && !containsNoCase(p.key, filter_)) continue;
                if (std::strcmp(section, p.section) != 0) {
                    section = p.section;
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Dummy(ImVec2(0, fs * 0.2f));
                    ImGui::TextColored(kAccent, "%s", sectionTitle(section));
                }
                ImGui::TableNextRow();
                ImGui::PushID(static_cast<int>(i));
                bool differs = !paramEqual(p, fac[i]);

                ImGui::TableSetColumnIndex(0);
                ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.62f);
                draftDirty_ |= editParam(p);
                ImGui::PopItemWidth();

                ImGui::TableSetColumnIndex(1);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(differs ? kChanged : kDim, "%s", paramText(fac[i]).c_str());

                ImGui::TableSetColumnIndex(2);
                if (differs && ImGui::SmallButton("Reset")) {
                    copyParam(p, fac[i]);
                    draftDirty_ = true;
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        if (ImGui::Button("Save")) {
            defaults = draft_;
            draftDirty_ = false;
            bool ok = saveIni(kDefaultsFile, describe(defaults), "ASCII Shader defaults (Change defaults screen)");
            status_ = ok ? "Saved." : "Couldn't write the file.";
            statusUntil_ = ImGui::GetTime() + 2.5;
        }
        ImGui::SameLine();
        if (ImGui::Button("Save & apply to scene")) {
            defaults = draft_;
            draftDirty_ = false;
            bool ok = saveIni(kDefaultsFile, describe(defaults), "ASCII Shader defaults (Change defaults screen)");
            a.applyToScene = true;
            status_ = ok ? "Saved and applied." : "Applied, but couldn't write the file.";
            statusUntil_ = ImGui::GetTime() + 2.5;
        }
        ImGui::SameLine();
        if (ImGui::Button("Copy from current scene")) {
            draft_ = current;
            draftDirty_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Factory values")) {
            draft_ = SceneParams{};
            draftDirty_ = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Back")) screen = Screen::Main;
        if (draftDirty_) {
            ImGui::SameLine();
            ImGui::TextColored(kChanged, "Unsaved changes");
        } else if (status_ && ImGui::GetTime() < statusUntil_) {
            ImGui::SameLine();
            ImGui::TextColored(kAccent, "%s", status_);
        }
    }
    ImGui::End();
    return a;
}
