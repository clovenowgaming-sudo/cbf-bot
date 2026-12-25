#include "MacroList.hpp"
#include "Bot.hpp"
#include <filesystem>

using namespace geode::prelude;

MacroList* MacroList::create(geode::Function<void()> onLoaded) {
    auto ret = new MacroList();
    if (ret->init(std::move(onLoaded))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool MacroList::init(geode::Function<void()> onLoaded) {
    if (!Popup::init(440.f, 290.f)) return false;
    m_onLoaded = std::move(onLoaded);
    this->setTitle("Saved macros");

    m_scroll = ScrollLayer::create({ 400.f, 220.f });
    m_scroll->setPosition({ 220.f, 135.f }); // anchored at its center
    m_mainLayer->addChild(m_scroll);

    auto path = CCLabelBMFont::create(Bot::aspDir().string().c_str(), "chatFont.fnt");
    path->limitLabelWidth(400.f, 0.5f, 0.1f);
    path->setPosition({ 220.f, 11.f });
    m_mainLayer->addChild(path);

    this->rebuild();
    return true;
}

void MacroList::rebuild() {
    constexpr float row = 40.f;
    auto content = m_scroll->m_contentLayer;
    content->removeAllChildren();
    m_files = Bot::get().list();

    float height = std::max(220.f, row * m_files.size());
    content->setContentSize({ 400.f, height });

    if (m_files.empty()) {
        auto empty = CCLabelBMFont::create("No macros yet", "bigFont.fnt");
        empty->setScale(0.5f);
        empty->setPosition({ 200.f, height / 2 });
        content->addChild(empty);
    }
    for (size_t i = 0; i < m_files.size(); ++i) {
        float y = height - row * (i + 0.5f);

        auto name = CCLabelBMFont::create(m_files[i].c_str(), "bigFont.fnt");
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(225.f, 0.6f, 0.15f);
        name->setPosition({ 168.f, y }); // right of Delete
        content->addChild(name);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        auto add = [&](char const* text, char const* bg, SEL_MenuHandler fn, float x) {
            auto spr = ButtonSprite::create(text, 60, true, "bigFont.fnt", bg, 28.f, 0.6f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, fn);
            btn->setTag(static_cast<int>(i));
            btn->setPosition({ x, y });
            menu->addChild(btn);
        };
        add("Load", "GJ_button_01.png", menu_selector(MacroList::onPick), 42.f);
        add("Delete", "GJ_button_06.png", menu_selector(MacroList::onDelete), 122.f);
        content->addChild(menu);
    }
    m_scroll->scrollToTop();
}

void MacroList::onPick(CCObject* sender) {
    auto& bot = Bot::get();
    bot.autosave(); // don't lose a recording in progress
    bot.mode = Mode::Idle;
    bot.armPlay = false;
    bot.liveValid = false;
    bot.resumeAt = -1;
    Bot::restoreStepFlags();
    bot.name = m_files.at(sender->getTag());
    auto res = bot.load();
    if (res.isErr()) {
        Notification::create(res.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    if (m_onLoaded) m_onLoaded();
    this->onClose(nullptr);
}

void MacroList::onDelete(CCObject* sender) {
    auto name = m_files.at(sender->getTag());
    Ref<MacroList> self = this;
    createQuickPopup("Delete", "Delete <cy>" + name + "</c>?", "Cancel", "Delete", [self, name](auto, bool yes) {
        if (!yes) return;
        std::error_code ec;
        std::filesystem::remove(Bot::get().pathFor(name), ec);
        self->rebuild();
    });
}
