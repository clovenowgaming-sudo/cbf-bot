#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>

class ToolsPopup : public geode::Popup {
public:
    static ToolsPopup* create();
private:
    geode::TextInput* m_speed = nullptr;
    geode::TextInput* m_tps = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    bool init();
    void apply(float speed, float tps);
    void onApply(cocos2d::CCObject*);
    void onReset(cocos2d::CCObject*);
    void onAudio(cocos2d::CCObject*);
};

class RenderPopup : public geode::Popup {
public:
    // startRender restarts the level in playback, stops on failure
    static RenderPopup* create(geode::Function<void()> startRender);
private:
    geode::Function<void()> m_start;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    bool init(geode::Function<void()> startRender);
    void refresh();
    void onRes(cocos2d::CCObject*);
    void onFps(cocos2d::CCObject*);
    void onRate(cocos2d::CCObject*);
    void onStart(cocos2d::CCObject*);
    void onStopRender(cocos2d::CCObject*);
    void onFolder(cocos2d::CCObject*);
    void onSound(cocos2d::CCObject*);
    void onMacro(cocos2d::CCObject*);
};

class ExtrasPopup : public geode::Popup {
public:
    static ExtrasPopup* create();
private:
    cocos2d::CCLabelBMFont* m_status = nullptr;
    bool init();
    void refresh();
    void onToggle(cocos2d::CCObject* sender);
};
