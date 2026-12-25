#pragma once
#include <Geode/Geode.hpp>

struct CountActions {
    geode::Function<void()> analyze, watch, record, load, files, sessions, render;
};

class CBCount : public geode::Popup {
public:
    static CBCount* create(CountActions actions);

private:
    CountActions m_actions;
    cocos2d::CCNode* m_page = nullptr;
    cocos2d::CCMenu* m_pageMenu = nullptr;
    int m_tab = 0;
    cocos2d::CCLabelBMFont* m_customPreview = nullptr;

    bool init(CountActions actions);
    void build();
    void onTab(cocos2d::CCObject*);
    void onToggle(cocos2d::CCObject*);
    void onCycle(cocos2d::CCObject*);
    void onAction(cocos2d::CCObject*);
};
