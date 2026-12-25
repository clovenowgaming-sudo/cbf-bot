#pragma once
#include <Geode/Geode.hpp>

namespace intro {
    bool wanted();           // toggle on and the loaded macro has counted windows
    cocos2d::CCNode* make(); // full-screen card for the current level
    void preview();
}
