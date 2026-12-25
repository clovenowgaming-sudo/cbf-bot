#include "ExtraPopups.hpp"
#include "Bot.hpp"
#include "Renderer.hpp"
#include "Tools.hpp"
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/utils/file.hpp>
#include <filesystem>

using namespace geode::prelude;

void tools::applyAudio() {
    auto engine = FMODAudioEngine::get();
    if (!engine || !engine->m_system) return;
    FMOD::ChannelGroup* group = nullptr;
    engine->m_system->getMasterChannelGroup(&group);
    if (group) group->setPitch(speedAudio ? speed : 1.f);
}

namespace {
    CCMenuItemSpriteExtra* button(CCObject* target, CCMenu* menu, char const* text, SEL_MenuHandler fn, float x, float y) {
        auto spr = ButtonSprite::create(text, 90, true, "bigFont.fnt", "GJ_button_01.png", 34.f, 0.75f);
        auto btn = CCMenuItemSpriteExtra::create(spr, target, fn);
        menu->addChildAtPosition(btn, Anchor::Center, { x, y });
        return btn;
    }

    int saved(char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); }
}

ToolsPopup* ToolsPopup::create() {
    auto ret = new ToolsPopup();
    if (ret->init()) { ret->autorelease(); return ret; }
    delete ret;
    return nullptr;
}

bool ToolsPopup::init() {
    if (!Popup::init(360.f, 230.f, "GJ_square05.png")) return false;
    this->setTitle("Speedhack / TPS");

    auto field = [this](char const* title, float value, float y) {
        auto label = CCLabelBMFont::create(title, "bigFont.fnt");
        label->setScale(0.55f);
        m_mainLayer->addChildAtPosition(label, Anchor::Center, { -80.f, y });
        auto input = TextInput::create(130.f, title);
        input->setCommonFilter(CommonFilter::Float);
        input->setString(fmt::format("{}", value));
        m_mainLayer->addChildAtPosition(input, Anchor::Center, { 60.f, y });
        return input;
    };
    m_speed = field("Speed", tools::speed, 55.f);
    m_tps = field("TPS", tools::tps, 15.f);

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setScale(0.7f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, { 0.f, -20.f });

    button(this, m_buttonMenu, "Apply", menu_selector(ToolsPopup::onApply), -110.f, -65.f);
    button(this, m_buttonMenu, "Reset", menu_selector(ToolsPopup::onReset), 0.f, -65.f);
    button(this, m_buttonMenu, "Audio", menu_selector(ToolsPopup::onAudio), 110.f, -65.f);
    this->apply(tools::speed, tools::tps);
    return true;
}

void ToolsPopup::apply(float speed, float tps) {
    auto& bot = Bot::get();
    tools::speed = std::clamp(speed, 0.05f, 10.f);
    // a recording or playback is tied to one TPS, don't change it midway
    if (bot.mode == Mode::Idle) tools::tps = std::clamp(tps, 240.f, 2000.f);
    bool noBypass = !tpsbypass::sync(tools::tps > 240.f);
    if (noBypass) tools::tps = 240.f;
    if (tools::modified()) bot.tainted = true;
    tools::applyAudio();
    m_speed->setString(fmt::format("{}", tools::speed));
    m_tps->setString(fmt::format("{}", tools::tps));
    m_status->setString(fmt::format("speed x{}  |  {} TPS  |  audio pitch {}",
        tools::speed, tools::tps, tools::speedAudio ? "on" : "off").c_str());
    if (noBypass) m_status->setString("TPS bypass: patch pattern not found in this GD build");
    else if (tools::tps > 240.f && Loader::get()->getLoadedMod("syzzi.click_between_frames"))
        m_status->setString("TPS set. Turn Click Between Frames off while using it");
    m_status->limitLabelWidth(330.f, 0.7f, 0.2f);
}

void ToolsPopup::onApply(CCObject*) {
    this->apply(
        numFromString<float>(m_speed->getString()).unwrapOr(1.f),
        numFromString<float>(m_tps->getString()).unwrapOr(240.f));
}
void ToolsPopup::onReset(CCObject*) { this->apply(1.f, 240.f); }
void ToolsPopup::onAudio(CCObject*) {
    tools::speedAudio = !tools::speedAudio;
    this->apply(tools::speed, tools::tps);
}

RenderPopup* RenderPopup::create(geode::Function<void()> startRender) {
    auto ret = new RenderPopup();
    if (ret->init(std::move(startRender))) { ret->autorelease(); return ret; }
    delete ret;
    return nullptr;
}

bool RenderPopup::init(geode::Function<void()> startRender) {
    if (!Popup::init(380.f, 240.f, "GJ_square04.png")) return false;
    m_start = std::move(startRender);
    this->setTitle("Render (FFmpeg)");

    m_status = CCLabelBMFont::create("", "bigFont.fnt");
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, { 0.f, 55.f });

    button(this, m_buttonMenu, "Size", menu_selector(RenderPopup::onRes), -115.f, 10.f);
    button(this, m_buttonMenu, "FPS", menu_selector(RenderPopup::onFps), 0.f, 10.f);
    button(this, m_buttonMenu, "Bitrate", menu_selector(RenderPopup::onRate), 115.f, 10.f);
    button(this, m_buttonMenu, "Start", menu_selector(RenderPopup::onStart), -115.f, -40.f);
    button(this, m_buttonMenu, "Stop", menu_selector(RenderPopup::onStopRender), 0.f, -40.f);
    button(this, m_buttonMenu, "Folder", menu_selector(RenderPopup::onFolder), 115.f, -40.f);
    button(this, m_buttonMenu, "Audio", menu_selector(RenderPopup::onSound), -60.f, -85.f);
    button(this, m_buttonMenu, "Macro", menu_selector(RenderPopup::onMacro), 60.f, -85.f);
    this->refresh();
    return true;
}

void RenderPopup::onSound(CCObject*) {
    Mod::get()->setSavedValue("r-audio", saved("r-audio", 1) ? 0 : 1);
    this->refresh();
}

void RenderPopup::onMacro(CCObject*) {
    Mod::get()->setSavedValue("r-macro", saved("r-macro", 1) ? 0 : 1);
    this->refresh();
}

void RenderPopup::refresh() {
    m_status->setString(fmt::format("{}p  {} fps  {} Mbps  audio {}  macro {}{}", saved("r-height", 720), saved("r-fps", 60),
        saved("r-mbps", 12), saved("r-audio", 1) ? "on" : "off", saved("r-macro", 1) ? "on" : "off", render::active() ? "  (rendering)" : "").c_str());
    m_status->limitLabelWidth(340.f, 0.5f, 0.2f);
}

void RenderPopup::onRes(CCObject*) {
    int h = saved("r-height", 720);
    Mod::get()->setSavedValue("r-height", h == 480 ? 720 : h == 720 ? 1080 : 480);
    this->refresh();
}
void RenderPopup::onFps(CCObject*) {
    Mod::get()->setSavedValue("r-fps", saved("r-fps", 60) == 60 ? 30 : 60);
    this->refresh();
}
void RenderPopup::onRate(CCObject*) {
    int m = saved("r-mbps", 12);
    Mod::get()->setSavedValue("r-mbps", m == 8 ? 12 : m == 12 ? 20 : 8);
    this->refresh();
}

void RenderPopup::onStart(CCObject*) {
    auto& bot = Bot::get();
    auto level = PlayLayer::get();
    if (!level) return;
    bool useMacro = saved("r-macro", 1) && !bot.macro.inputs.empty();
    auto file = useMacro ? bot.name : Bot::sanitize(std::string(level->m_level->m_levelName));
    auto res = render::start(file, saved("r-height", 720), saved("r-fps", 60), saved("r-mbps", 12), saved("r-audio", 1) != 0);
    if (res.isErr()) return m_status->setString(res.unwrapErr().c_str());
    Notification::create("Rendering with " + res.unwrap(), NotificationIcon::Info)->show();
    auto start = std::move(m_start);
    this->onClose(nullptr); // must not touch members after this
    start();
}

void RenderPopup::onStopRender(CCObject*) {
    render::stop();
    this->refresh();
}

void RenderPopup::onFolder(CCObject*) {
    std::error_code ec;
    std::filesystem::create_directories(render::folder().string(), ec);
    file::openFolder(render::folder());
}

namespace {
    constexpr char const* kKeys[] = { "x-hitbox", "x-trail", "x-noclip", "x-labels", "x-sfx" };
    constexpr char const* kNames[] = { "Hitbox", "Trail", "Noclip", "Labels", "SFX" };
}

ExtrasPopup* ExtrasPopup::create() {
    auto ret = new ExtrasPopup();
    if (ret->init()) { ret->autorelease(); return ret; }
    delete ret;
    return nullptr;
}

bool ExtrasPopup::init() {
    if (!Popup::init(380.f, 240.f, "GJ_square05.png")) return false;
    this->setTitle("Extras");

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, { 0.f, 55.f });

    for (int i = 0; i < 5; ++i)
        button(this, m_buttonMenu, kNames[i], menu_selector(ExtrasPopup::onToggle),
            (i % 3 - 1) * 115.f, i < 3 ? 15.f : -30.f)->setTag(i);
    this->refresh();
    return true;
}

void ExtrasPopup::refresh() {
    std::string text;
    for (int i = 0; i < 5; ++i) {
        bool on = Mod::get()->getSavedValue<bool>(kKeys[i], i == 4);
        text += fmt::format("{}: {}{}", kNames[i], on ? "on" : "off", i == 2 ? "\n" : i == 4 ? "" : "   ");
    }
    m_status->setString(text.c_str());
    m_status->limitLabelWidth(350.f, 0.75f, 0.2f);
}

void ExtrasPopup::onToggle(CCObject* sender) {
    int i = sender->getTag();
    Mod::get()->setSavedValue(kKeys[i], !Mod::get()->getSavedValue<bool>(kKeys[i], i == 4));
    this->refresh();
}

