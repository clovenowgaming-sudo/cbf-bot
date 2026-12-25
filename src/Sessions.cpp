#include "Sessions.hpp"
#include "Bot.hpp"
#include "Extras.hpp"
#include <algorithm>

using namespace geode::prelude;

static std::string utf8(std::filesystem::path const& p) {
    auto u = p.u8string();
    return { u.begin(), u.end() };
}

std::filesystem::path SessionList::dir() {
    auto s = Bot::root().string() + "/sessions";
    std::filesystem::path d(std::u8string(s.begin(), s.end()));
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    return d;
}

SessionList* SessionList::create(geode::Function<void(bool)> start) {
    auto ret = new SessionList();
    if (ret->init(std::move(start))) { ret->autorelease(); return ret; }
    delete ret;
    return nullptr;
}

bool SessionList::init(geode::Function<void(bool)> start) {
    if (!Popup::init(440.f, 290.f)) return false;
    m_start = std::move(start);
    this->setTitle("Count sessions");
    m_scroll = ScrollLayer::create({ 400.f, 225.f });
    m_scroll->setPosition({ 220.f, 133.f }); // anchored at its center
    m_mainLayer->addChild(m_scroll);
    this->rebuild();
    return true;
}

void SessionList::rebuild() {
    constexpr float row = 40.f;
    auto content = m_scroll->m_contentLayer;
    content->removeAllChildren();
    m_files.clear();
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(dir(), ec))
        if (e.path().extension() == ".gdr2") m_files.push_back(e.path());
    std::sort(m_files.begin(), m_files.end());

    float height = std::max(225.f, row * m_files.size());
    content->setContentSize({ 400.f, height });
    if (m_files.empty()) {
        auto empty = CCLabelBMFont::create("No sessions yet. Run Analyze", "bigFont.fnt");
        empty->setScale(0.45f);
        empty->setPosition({ 200.f, height / 2 });
        content->addChild(empty);
    }
    for (size_t i = 0; i < m_files.size(); ++i) {
        float y = height - row * (i + 0.5f);
        auto name = CCLabelBMFont::create(utf8(m_files[i].stem()).c_str(), "bigFont.fnt");
        name->setAnchorPoint({ 0.f, 0.5f });
        name->limitLabelWidth(165.f, 0.55f, 0.1f);
        name->setPosition({ 6.f, y });
        content->addChild(name);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        auto add = [&](char const* text, char const* bg, SEL_MenuHandler fn, float x) {
            auto btn = CCMenuItemSpriteExtra::create(
                ButtonSprite::create(text, 55, true, "bigFont.fnt", bg, 28.f, 0.6f), this, fn);
            btn->setTag(static_cast<int>(i));
            btn->setPosition({ x, y });
            menu->addChild(btn);
        };
        add("Play", "GJ_button_01.png", menu_selector(SessionList::onPlay), 215.f);
        add("Render", "GJ_button_02.png", menu_selector(SessionList::onRender), 290.f);
        add("Delete", "GJ_button_06.png", menu_selector(SessionList::onDelete), 365.f);
        content->addChild(menu);
    }
    m_scroll->scrollToTop();
}

void SessionList::open(int index, bool render) {
    auto& bot = Bot::get();
    auto path = m_files.at(index);
    bot.autosave(); // don't lose a recording in progress
    bot.mode = Mode::Idle;
    bot.armPlay = false;
    bot.noMacro = false;
    bot.resumeAt = -1;
    bot.liveValid = false;
    bot.name = utf8(path.stem());
    auto res = bot.loadFrom(path);
    if (res.isErr()) {
        Notification::create(res.unwrapErr(), NotificationIcon::Error)->show();
        return;
    }
    counter::loadWindows(path.replace_extension(".windows"));
    auto start = std::move(m_start);
    this->onClose(nullptr); // no member access after this
    start(render);
}

void SessionList::onPlay(CCObject* sender) { this->open(sender->getTag(), false); }
void SessionList::onRender(CCObject* sender) { this->open(sender->getTag(), true); }

void SessionList::onDelete(CCObject* sender) {
    auto path = m_files.at(sender->getTag());
    Ref<SessionList> self = this;
    createQuickPopup("Delete", "Delete this session?", "Cancel", "Delete", [self, path](auto, bool yes) mutable {
        if (!yes) return;
        std::error_code ec;
        std::filesystem::remove(path, ec);
        std::filesystem::remove(path.replace_extension(".windows"), ec);
        self->rebuild();
    });
}
