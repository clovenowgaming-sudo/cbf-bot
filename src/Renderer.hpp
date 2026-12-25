#pragma once
#include <Geode/Geode.hpp>
#include <string>

class PlayLayer;

namespace render {
    bool active();
    // starts an MP4 in <save dir>/renders, returns the codec name
    geode::Result<std::string> start(std::string const& name, int height, int fps, int mbps, bool audio);
    void frame(PlayLayer* pl, float dt); // call once per game frame
    void tick();    // every physics step
    void onReset(); // level restarted
    bool fixedStep(); // true during the video pass
    bool holdGame();  // true while the intro card is being written
    void levelDone();          // keep a short tail, then stop
    void stop();
    int fps();
    asp::fs::Path folder();
}
