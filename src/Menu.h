#pragma once

#include "Settings.h"

// Full-screen menus drawn with Dear ImGui over the (dimmed) scene:
// title / pause menu, Settings, and the "Change defaults" parameter list.
class Menu {
public:
    enum class Screen { None, Main, Settings, Defaults };

    // What the user asked for this frame; main.cpp carries it out.
    struct Actions {
        bool resume = false;        // close the menu
        bool dropForest = false, dropDeer = false, dropIsland = false;
        bool leaveWalk = false;     // back to the orbit view
        bool quit = false;
        bool settingsChanged = false;
        bool applyToScene = false;  // replace the scene's params with draft()
    };

    static constexpr const char* kSettingsFile = "settings.ini";
    static constexpr const char* kDefaultsFile = "defaults.ini";

    Screen screen = Screen::Main;
    bool open() const { return screen != Screen::None; }
    void show(Screen s = Screen::Main) {
        screen = s;
        if (s == Screen::Defaults) needDraft_ = true;
    }

    // `started` = the user has left the title menu once (changes "Explore" to "Resume").
    Actions draw(AppSettings& app, SceneParams& defaults, const SceneParams& current,
                 bool started, bool walking, bool hasIslands);

    const SceneParams& draft() const { return draft_; }

private:
    Actions drawMain(bool started, bool walking, bool hasIslands);
    Actions drawSettings(AppSettings& app);
    Actions drawDefaults(SceneParams& defaults, const SceneParams& current);
    void enterDefaults(const SceneParams& defaults);

    SceneParams draft_;          // the defaults being edited (saved on "Save")
    bool draftDirty_ = false;
    bool needDraft_ = true;      // reload draft_ from the saved defaults on the next draw
    char filter_[64] = "";
    const char* status_ = nullptr;  // short message under the buttons ("Saved", ...)
    double statusUntil_ = 0.0;
};
