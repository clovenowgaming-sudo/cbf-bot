#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <filesystem>

class SessionList : public geode::Popup {
public:
    // start(render) is called after the session has been loaded
    static SessionList* create(geode::Function<void(bool)> start);
    static std::filesystem::path dir();

private:
    geode::Function<void(bool)> m_start;
    geode::ScrollLayer* m_scroll = nullptr;
    std::vector<std::filesystem::path> m_files;

    bool init(geode::Function<void(bool)> start);
    void rebuild();
    void open(int index, bool render);
    void onPlay(cocos2d::CCObject* sender);
    void onRender(cocos2d::CCObject* sender);
    void onDelete(cocos2d::CCObject* sender);
};
