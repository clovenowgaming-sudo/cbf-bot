#pragma once
#include <Geode/Geode.hpp>
#include <Geode/utils/file.hpp>

class TransferPopup : public geode::Popup {
public:
    static TransferPopup* create(geode::Function<void()> onChange);

private:
    geode::Function<void()> m_onChange;
    cocos2d::CCLabelBMFont* m_info = nullptr;
    geode::async::TaskHolder<geode::utils::file::PickResult> m_picker;

    bool init(geode::Function<void()> onChange);
    void say(std::string const& message);

    void onImport(cocos2d::CCObject*);
    void onExport(cocos2d::CCObject*);
};
