#pragma once

// speedhack and TPS bypass state
namespace tools {
    inline float speed = 1.f;
    inline float tps = 240.f;
    inline bool speedAudio = true;

    void applyAudio(); // pitch the music with the speedhack
}

namespace tpsbypass {
    // applies or removes the step-count patch; false if it is unavailable
    bool sync(bool enable);
}

namespace tools {
    inline bool modified() { return speed != 1.f || tps != 240.f; }
}
