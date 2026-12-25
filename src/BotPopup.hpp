#pragma once
#include <Geode/Geode.hpp>
#include <Geode/binding/PauseLayer.hpp>
#include <Geode/ui/TextInput.hpp>

class BotPopup : public geode::Popup {
public:
    static BotPopup* create(PauseLayer* pause);
    void openSessions();
    void startRender(bool startEncoder);

private:
    PauseLayer* m_pause = nullptr;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;

    bool init(PauseLayer* pause);
    void refresh(std::string const& message = "");
    void syncName();
    bool usable(bool needMacro);
    void restartInPlayback();
    void onContinue(cocos2d::CCObject*);
    void onExtras(cocos2d::CCObject*);
    void onCount(cocos2d::CCObject*);

    void onRecord(cocos2d::CCObject*);
    void onPlay(cocos2d::CCObject*);
    void onStop(cocos2d::CCObject*);
    void onSave(cocos2d::CCObject*);
    void onLoad(cocos2d::CCObject*);
    void onFolder(cocos2d::CCObject*);
    void onSettings(cocos2d::CCObject*);
    void onFiles(cocos2d::CCObject*);
    void onRender(cocos2d::CCObject*);
    void onTools(cocos2d::CCObject*);
};
