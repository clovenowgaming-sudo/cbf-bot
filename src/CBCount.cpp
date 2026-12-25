#include "CBCount.hpp"
#include "Bot.hpp"
#include "Extras.hpp"
#include "IntroCard.hpp"
#include <Geode/ui/TextInput.hpp>

using namespace geode::prelude;

namespace {
    struct Toggle { char const* text; char const* key; bool def; };
    Toggle const kToggles[] = {
        { "Count releases (ship/wave)", "cb-releases2", true }, // 0: counter tab
        { "Hitboxes", "x-hitbox", false }, { "Noclip", "x-noclip", false },      // 1-4: macro tab
        { "Trail", "x-trail", false }, { "Labels", "x-labels", false },
        { "Frame windows", "hud-counters", true }, { "Circles", "hud-circles", true }, // 5-8: HUD tab
        { "ms / Hz", "hud-last", true }, { "Precision", "hud-percent", true },
        { "Click sounds", "x-sfx", true },                                        // 9: settings tab
        { "Intro card (render)", "hud-intro", true },                             // 10: HUD tab
        { "Frame gaps", "hud-gaps", true }, { "Hit borders", "x-borders", false }, // 11-12
        { "ms/Hz under rows", "hud-msunder", false },                             // 13
    };
    constexpr char const* kModes[] = { "Fast", "Balanced", "Precise" };
}

CBCount* CBCount::create(CountActions actions) {
    auto ret = new CBCount();
    if (ret->init(std::move(actions))) { ret->autorelease(); return ret; }
    delete ret;
    return nullptr;
}

bool CBCount::init(CountActions actions) {
    if (!Popup::init(440.f, 290.f, "GJ_square05.png")) return false;
    m_actions = std::move(actions);
    this->setTitle("CB Count");
    char const* tabs[] = { "Counter", "Macro", "HUD", "Settings" };
    for (int i = 0; i < 4; ++i) {
        auto btn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create(tabs[i], 70, true, "bigFont.fnt", "GJ_button_04.png", 26.f, 0.6f),
            this, menu_selector(CBCount::onTab));
        btn->setTag(i);
        m_buttonMenu->addChildAtPosition(btn, Anchor::Top, { (i - 1.5f) * 100.f, -50.f });
    }
    this->build();
    return true;
}

void CBCount::build() {
    if (m_page) m_page->removeFromParent();
    m_customPreview = nullptr;
    m_page = CCNode::create();
    m_mainLayer->addChild(m_page);
    m_pageMenu = CCMenu::create();
    m_pageMenu->setPosition({ 0.f, 0.f });
    m_page->addChild(m_pageMenu);

    auto text = [this](std::string const& s, float x, float y, float scale, float maxWidth = 200.f) {
        auto label = CCLabelBMFont::create(s.c_str(), "bigFont.fnt");
        label->setAnchorPoint({ 0.f, 0.5f });
        label->setPosition({ x, y });
        label->limitLabelWidth(maxWidth, scale, 0.1f);
        m_page->addChild(label);
        return label;
    };
    auto button = [this](char const* s, int tag, SEL_MenuHandler fn, float x, float y, int width, char const* bg) {
        auto btn = CCMenuItemSpriteExtra::create(
            ButtonSprite::create(s, width, true, "bigFont.fnt", bg, 30.f, 0.65f), this, fn);
        btn->setTag(tag);
        btn->setPosition({ x, y });
        if (width == 34) { btn->setScale(0.75f); btn->m_baseScale = 0.75f; }
        m_pageMenu->addChild(btn);
    };
    auto toggle = [&](int i, float x, float y) {
        auto const& t = kToggles[i];
        bool on = Mod::get()->getSavedValue<bool>(t.key, t.def);
        button(on ? "ON" : "OFF", i, menu_selector(CBCount::onToggle), x, y, 34, on ? "GJ_button_01.png" : "GJ_button_06.png");
        text(t.text, x + 30.f, y, 0.4f, 170.f);
    };

    auto& bot = Bot::get();
    text(fmt::format("{}  |  {} inputs", bot.name, bot.macro.inputs.size()), 20.f, 205.f, 0.4f, 400.f);

    if (m_tab == 0) {
        static constexpr char const* kNames[] = { "0-1", "2", "3", "4", "5-6", "7-8", "9-12", "13-16", "17-24" };
        static constexpr int kUpTo[] = { 1, 2, 3, 4, 6, 8, 12, 16, 24 };
        static ccColor3B const kColors[] = { { 255, 90, 90 }, { 255, 180, 90 }, { 255, 255, 130 }, { 255, 255, 255 },
            { 150, 255, 150 }, { 150, 200, 255 }, { 135, 135, 255 }, { 190, 140, 255 }, { 255, 145, 255 } };
        int count[9] = {};
        bool scanned = false;
        for (auto const& in : bot.macro.inputs) {
            double w = counter::window(in);
            if (w < 0) continue;
            scanned = true;
            for (int i = 0; i < 9; ++i)
                if (counter::frames(w) <= kUpTo[i]) { ++count[i]; break; }
        }
        for (int i = 0; i < 9; ++i) {
            float y = 185.f - i * 19.f;
            text(kNames[i], 30.f, y, 0.45f)->setColor(kColors[i]);
            text(scanned ? fmt::format("{}", count[i]) : "-", 130.f, y, 0.45f);
        }
        button("Analyze", 0, menu_selector(CBCount::onAction), 315.f, 175.f, 160, "GJ_button_01.png");
        button("Watch", 1, menu_selector(CBCount::onAction), 237.f, 137.f, 55, "GJ_button_02.png");
        button("Sessions", 5, menu_selector(CBCount::onAction), 320.f, 137.f, 70, "GJ_button_03.png");
        button("Render", 7, menu_selector(CBCount::onAction), 402.f, 137.f, 55, "GJ_button_06.png");
        int mode = std::clamp(Mod::get()->getSavedValue<int>("cb-mode", 1), 0, 2);
        text("Analysis", 210.f, 96.f, 0.45f);
        button(kModes[mode], 0, menu_selector(CBCount::onCycle), 365.f, 96.f, 80, "GJ_button_04.png");
        toggle(0, 225.f, 58.f);
    }
    else if (m_tab == 1) {
        for (int i = 1; i <= 4; ++i) toggle(i, 40.f, 180.f - (i - 1) * 36.f);
        button("Record", 2, menu_selector(CBCount::onAction), 340.f, 175.f, 90, "GJ_button_06.png");
        button("Load", 3, menu_selector(CBCount::onAction), 340.f, 135.f, 90, "GJ_button_01.png");
        button("Import/Export", 4, menu_selector(CBCount::onAction), 340.f, 95.f, 130, "GJ_button_02.png");
    }
    else if (m_tab == 2) {
        constexpr int kList[] = { 5, 6, 7, 8, 10, 11, 12, 13 };
        for (int row = 0; row < 8; ++row) toggle(kList[row], 30.f, 184.f - row * 23.f);
        button("Preview intro", 6, menu_selector(CBCount::onAction), 315.f, 14.f, 110, "GJ_button_02.png");

        // miniature of the in-video HUD
        auto box = CCLayerColor::create({ 0, 0, 0, 220 }, 220.f, 130.f);
        box->setPosition({ 205.f, 68.f });
        m_page->addChild(box);
        auto mini = [&](std::string const& s, float x, float y, ccColor3B color) {
            auto label = text(s, 205.f + x, 68.f + y, 0.28f, 100.f);
            label->setColor(color);
            return label;
        };
        auto on = [](char const* key) { return Mod::get()->getSavedValue<bool>(key, true); };
        if (on("hud-counters")) {
            static constexpr char const* kRows[] = { "0-1: 0", "2: 1", "3: 0", "4: 0", "5-6: 2" };
            static ccColor3B const kColors[] = { { 255, 90, 90 }, { 255, 180, 90 }, { 255, 255, 130 },
                { 255, 255, 255 }, { 150, 255, 150 } };
            for (int i = 0; i < 5; ++i) mini(kRows[i], 6.f, 118.f - i * 11.f, kColors[i]);
            m_customPreview = mini(Mod::get()->getSavedValue<std::string>("hud-text", ""), 6.f, 60.f, { 255, 255, 255 });
        }
        if (on("hud-last")) mini("8.333 MS", 165.f, 118.f, { 255, 180, 90 });
        if (on("hud-percent")) {
            mini("14.28%", 6.f, 22.f, { 255, 255, 255 });
            mini("180.00", 6.f, 10.f, { 255, 255, 255 });
        }

        auto input = geode::TextInput::create(220.f, "Your text under the rows");
        input->setPosition({ 315.f, 40.f });
        input->setCommonFilter(geode::CommonFilter::Any);
        input->setString(Mod::get()->getSavedValue<std::string>("hud-text", ""));
        input->setCallback([this](std::string const& value) {
            Mod::get()->setSavedValue("hud-text", value);
            if (!m_customPreview) return;
            m_customPreview->setString(value.c_str());
            m_customPreview->limitLabelWidth(100.f, 0.28f, 0.08f);
        });
        m_page->addChild(input);
    }
    else {
        toggle(9, 60.f, 175.f);
        text("Click volume", 45.f, 130.f, 0.45f);
        button(fmt::format("{}", Mod::get()->getSavedValue<int>("cb-volume", 85)).c_str(), 1,
            menu_selector(CBCount::onCycle), 300.f, 130.f, 80, "GJ_button_04.png");
        text("Survive check, sounds and frame fix: main menu > Options", 45.f, 80.f, 0.35f, 360.f);
    }
}

void CBCount::onTab(CCObject* sender) {
    m_tab = sender->getTag();
    this->build();
}

void CBCount::onToggle(CCObject* sender) {
    auto const& t = kToggles[sender->getTag()];
    Mod::get()->setSavedValue(t.key, !Mod::get()->getSavedValue<bool>(t.key, t.def));
    // rebuilding inside the callback would free the button being pressed
    Ref<CBCount> self = this;
    queueInMainThread([self] { self->build(); });
}

void CBCount::onCycle(CCObject* sender) {
    if (sender->getTag() == 0)
        Mod::get()->setSavedValue("cb-mode", (Mod::get()->getSavedValue<int>("cb-mode", 1) + 1) % 3);
    else {
        int v = Mod::get()->getSavedValue<int>("cb-volume", 85);
        Mod::get()->setSavedValue("cb-volume", v >= 100 ? 25 : v >= 85 ? 100 : v + 20);
    }
    Ref<CBCount> self = this;
    queueInMainThread([self] { self->build(); });
}

void CBCount::onAction(CCObject* sender) {
    int id = sender->getTag();
    if (id == 6) return intro::preview(); // stays open behind the preview
    auto actions = std::move(m_actions);
    this->onClose(nullptr); // no member access after this
    if (id == 0) actions.analyze();
    else if (id == 1) actions.watch();
    else if (id == 2) actions.record();
    else if (id == 3) actions.load();
    else if (id == 4) actions.files();
    else if (id == 7) actions.render();
    else actions.sessions();
}
