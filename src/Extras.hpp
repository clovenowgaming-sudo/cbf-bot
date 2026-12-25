#pragma once
#include <Geode/Geode.hpp>
#include <cstdint>
#include <filesystem>

class PlayLayer;
struct SubInput;

// visuals and practice helpers
namespace extras {
    inline bool hitbox() { return geode::Mod::get()->getSavedValue<bool>("x-hitbox", false); }
    inline bool trail() { return geode::Mod::get()->getSavedValue<bool>("x-trail", false); }
    inline bool noclip() { return geode::Mod::get()->getSavedValue<bool>("x-noclip", false); }
    inline bool labels() { return geode::Mod::get()->getSavedValue<bool>("x-labels", false); }
    inline bool sfx() { return geode::Mod::get()->getSavedValue<bool>("x-sfx", true); }
    void playWindow(SubInput const& in); // ding for a counted input
    void step();                          // every physics step (accuracy)
    void reset();                         // level restarted
    void flash(int r, int g, int b);      // screen border flash ("Hit borders")
}

// frame window counter: shifts each input and replays the level to see if it survives
namespace counter {
    bool active();
    void begin();                 // call right before restarting in playback
    void frame(PlayLayer* pl);    // after each fast-forwarded scheduler update
    void died();
    void observe(PlayLayer* pl);   // after each tick of player 1
    void completed();
    void cancel();
    int64_t forcedUntil();        // playback follows the recorded path before this step
    bool takeDone();              // true once after a successful count
    void loadWindows();           // <macro>.windows next to the macro
    void loadWindows(std::filesystem::path const& file);
    double window(SubInput const& in); // width in ticks, -1 if not counted
    int frames(double width);
    bool gaps(SubInput const& in); // window has holes or a second island
    float stepTime();             // game time to simulate per screen frame
}
