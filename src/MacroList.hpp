#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/ScrollLayer.hpp>

class MacroList : public geode::Popup {
public:
    static MacroList* create(geode::Function<void()> onLoaded);

private:
    geode::Function<void()> m_onLoaded;
    geode::ScrollLayer* m_scroll = nullptr;
    std::vector<std::string> m_files;

    bool init(geode::Function<void()> onLoaded);
    void rebuild();
    void onPick(cocos2d::CCObject* sender);
    void onDelete(cocos2d::CCObject* sender);
};
