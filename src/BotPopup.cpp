#include "BotPopup.hpp"
#include "Bot.hpp"
#include "TransferPopup.hpp"
#include "MacroList.hpp"
#include "Extras.hpp"
#include "CBCount.hpp"
#include "Sessions.hpp"
#include "ExtraPopups.hpp"
#include "Tools.hpp"
#include "Renderer.hpp"
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/GameManager.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>

BotPopup* BotPopup::create(PauseLayer* pause) {
    auto ret = new BotPopup();
    if (ret->init(pause)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool BotPopup::init(PauseLayer* pause) {
    if (!Popup::init(420.f, 285.f)) return false;
    m_pause = pause;
    this->setTitle("CBFBot");

    m_input = TextInput::create(300.f, "macro name");
    m_input->setCommonFilter(CommonFilter::Name);
    m_input->setString(Bot::get().name);
    m_mainLayer->addChildAtPosition(m_input, Anchor::Center, { 0.f, 80.f });

    m_status = CCLabelBMFont::create("", "chatFont.fnt");
    m_status->setScale(0.75f);
    m_mainLayer->addChildAtPosition(m_status, Anchor::Center, { 0.f, 52.f });

    auto add = [this](char const* text, SEL_MenuHandler fn, char const* bg, int column, float y) {
        auto spr = ButtonSprite::create(text, 70, true, "bigFont.fnt", bg, 32.f, 0.65f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, fn);
        m_buttonMenu->addChildAtPosition(btn, Anchor::Center, { (column - 1.5f) * 100.f, y });
    };
    // macro
    add("Record", menu_selector(BotPopup::onRecord), "GJ_button_01.png", 0, 20.f);
    add("Play", menu_selector(BotPopup::onPlay), "GJ_button_01.png", 1, 20.f);
    add("Continue", menu_selector(BotPopup::onContinue), "GJ_button_01.png", 2, 20.f);
    add("Stop", menu_selector(BotPopup::onStop), "GJ_button_06.png", 3, 20.f);
    // files
    add("Save", menu_selector(BotPopup::onSave), "GJ_button_02.png", 0, -20.f);
    add("Load", menu_selector(BotPopup::onLoad), "GJ_button_02.png", 1, -20.f);
    add("Files", menu_selector(BotPopup::onFiles), "GJ_button_02.png", 2, -20.f);
    add("Folder", menu_selector(BotPopup::onFolder), "GJ_button_02.png", 3, -20.f);
    // tools
    add("CB Count", menu_selector(BotPopup::onCount), "GJ_button_03.png", 0, -60.f);
    add("Render", menu_selector(BotPopup::onRender), "GJ_button_03.png", 1, -60.f);
    add("Speed", menu_selector(BotPopup::onTools), "GJ_button_03.png", 2, -60.f);
    add("Extras", menu_selector(BotPopup::onExtras), "GJ_button_03.png", 3, -60.f);

    auto options = CCMenuItemSpriteExtra::create(
        ButtonSprite::create("Options", 90, true, "bigFont.fnt", "GJ_button_04.png", 30.f, 0.65f),
        this, menu_selector(BotPopup::onSettings));
    m_buttonMenu->addChildAtPosition(options, Anchor::Center, { 0.f, -108.f });

    this->refresh();
    return true;
}

void BotPopup::refresh(std::string const& message) {
    auto& bot = Bot::get();
    auto mode = bot.mode == Mode::Record ? "RECORDING" : bot.mode == Mode::Play ? "PLAYING" : "IDLE";
    auto text = message.empty() ? fmt::format("{} | {} inputs", mode, bot.macro.inputs.size()) : message;
    m_status->setString(text.c_str());
    m_status->limitLabelWidth(380.f, 0.75f, 0.2f);
}

void BotPopup::syncName() {
    Bot::get().name = m_input->getString();
}

// shared checks; false (with a message) if the macro can't be used here
bool BotPopup::usable(bool needMacro) {
    auto pl = PlayLayer::get();
    if (!pl) return false;
    auto& bot = Bot::get();
    if (auto cbf = Loader::get()->getLoadedMod("syzzi.click_between_frames");
        cbf && cbf->getSettingValue<bool>("physics-bypass")) {
        this->refresh("Turn off CBF Physics Bypass first");
        return false;
    }
    if (needMacro && bot.macro.inputs.empty()) {
        this->refresh("Load a macro first");
        return false;
    }
    if (needMacro && bot.macro.platformer != pl->m_level->isPlatformer()) {
        this->refresh("Wrong macro type (classic/platformer)");
        return false;
    }
    return true;
}

static void useMacroRate() {
    auto rate = Bot::get().macro.framerate;
    tools::tps = rate > 240 ? static_cast<float>(rate) : 240.f;
}

// Record never restarts: it keeps what was played in this attempt
void BotPopup::onRecord(CCObject*) {
    if (!this->usable(false)) return;
    auto& bot = Bot::get();
    auto pl = PlayLayer::get();
    render::stop();
    if (bot.mode == Mode::Play) Bot::restoreStepFlags();

    bot.name = bot.freeName(Bot::sanitize(std::string(pl->m_level->m_levelName)));
    bot.macro = Macro();
    bot.macro.gameVersion = 22091;
    bot.macro.framerate = tools::tps;
    bot.macro.platformer = pl->m_level->isPlatformer();
    bot.macro.clickBetweenSteps = pl->m_clickBetweenSteps;
    bot.macro.clickOnSteps = pl->m_clickOnSteps;
    bot.macro.levelInfo = gdr::Level(std::string(pl->m_level->m_levelName),
        static_cast<uint32_t>(pl->m_level->m_levelID.value()));
    if (bot.liveValid) {
        bot.macro.inputs = bot.live;
        bot.macro.path = bot.livePath;
    }
    bot.armPlay = false;
    bot.resumeAt = -1;
    bot.savedStep = 0;
    bot.mode = Mode::Record;

    Notification::create(bot.liveValid ? "Recording " + bot.name : "Restart the level for a clean recording",
        NotificationIcon::Info)->show();
    this->onClose(nullptr);
}

void BotPopup::onPlay(CCObject*) {
    this->syncName();
    if (!this->usable(true)) return;
    auto& bot = Bot::get();
    auto pl = PlayLayer::get();
    render::stop();
    bot.autosave();
    useMacroRate();
    bot.resumeAt = -1;
    if (bot.step <= 0) {
        bot.mode = Mode::Play;
        bot.rewindTimeline(bot.step);
        pl->m_clickBetweenSteps = bot.macro.clickBetweenSteps;
        pl->m_clickOnSteps = bot.macro.clickOnSteps;
    }
    else {
        if (bot.mode == Mode::Play) Bot::restoreStepFlags();
        bot.mode = Mode::Idle;
        bot.armPlay = true;
        Notification::create("Playback starts on your next attempt", NotificationIcon::Info)->show();
    }
    this->onClose(nullptr);
}

// these two need the level from step 0
void BotPopup::restartInPlayback() {
    auto& bot = Bot::get();
    if (auto pl = PlayLayer::get(); pl && pl->m_isPracticeMode && !counter::active()) pl->togglePracticeMode(false);
    if (bot.noMacro) tools::tps = 240.f;
    else useMacroRate();
    bot.armPlay = false;
    bot.mode = Mode::Play;
    auto pause = m_pause;
    this->onClose(nullptr);
    pause->onRestartFull(nullptr);
}

void BotPopup::onContinue(CCObject*) {
    this->syncName();
    if (!this->usable(true)) return;
    auto& bot = Bot::get();
    render::stop();
    bot.autosave();
    bot.resumeAt = bot.macro.resumeStep ? static_cast<int64_t>(bot.macro.resumeStep)
        : static_cast<int64_t>(bot.macro.inputs.back().frame);
    bot.savedStep = bot.resumeAt;
    this->restartInPlayback();
}

void BotPopup::onStop(CCObject*) {
    counter::cancel();
    auto& bot = Bot::get();
    bot.autosave();
    if (bot.mode == Mode::Play) Bot::restoreStepFlags();
    bot.mode = Mode::Idle;
    bot.armPlay = false;
    bot.resumeAt = -1;
    bot.liveValid = false;
    render::stop();
    this->refresh();
}

void BotPopup::onSave(CCObject*) {
    this->syncName();
    auto res = Bot::get().save();
    this->refresh(res.isOk() ? "Saved" : res.unwrapErr());
}

void BotPopup::onLoad(CCObject*) {
    Ref<BotPopup> self = this;
    MacroList::create([self] {
        self->m_input->setString(Bot::get().name);
        self->refresh(fmt::format("Loaded {} inputs", Bot::get().macro.inputs.size()));
    })->show();
}

void BotPopup::onFolder(CCObject*) { Bot::dir(); file::openFolder(Bot::aspDir()); }
void BotPopup::onSettings(CCObject*) { openSettingsPopup(Mod::get()); }

void BotPopup::onFiles(CCObject*) {
    this->syncName();
    Ref<BotPopup> self = this;
    TransferPopup::create([self] {
        if (Bot::get().mode == Mode::Idle) Bot::restoreStepFlags();
        self->m_input->setString(Bot::get().name);
        self->refresh();
    })->show();
}

void BotPopup::onTools(CCObject*) { ToolsPopup::create()->show(); }

void BotPopup::onRender(CCObject*) {
    this->syncName();
    Ref<BotPopup> self = this;
    RenderPopup::create([self] { self->startRender(false); })->show();
}

void BotPopup::onExtras(CCObject*) {
    ExtrasPopup::create()->show();
}

void BotPopup::onCount(CCObject*) {
    this->syncName();
    Ref<BotPopup> self = this;
    CountActions actions;
    actions.analyze = [self] {
        Bot::get().autosave();
        Bot::get().resumeAt = -1;
        Bot::get().noMacro = false;
        render::stop();
        if (!self->usable(true)) return;
        counter::begin();
        if (!counter::active()) return self->refresh("No clicks to count");
        self->restartInPlayback();
    };
    actions.watch = [self] { self->onPlay(nullptr); };
    actions.record = [self] { self->onRecord(nullptr); };
    actions.load = [self] { self->onLoad(nullptr); };
    actions.files = [self] { self->onFiles(nullptr); };
    actions.sessions = [self] { self->openSessions(); };
    actions.render = [self] { self->startRender(true); };
    CBCount::create(std::move(actions))->show();
}

void BotPopup::openSessions() {
    Ref<BotPopup> self = this;
    SessionList::create([self](bool video) {
        if (!self->usable(true)) return;
        render::stop();
        if (video) {
            auto saved = [](char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); };
            auto res = render::start(Bot::get().name, saved("r-height", 720), saved("r-fps", 60),
                saved("r-mbps", 12), saved("r-audio", 1) != 0);
            if (res.isErr()) return self->refresh(res.unwrapErr());
        }
        self->restartInPlayback();
    })->show();
}

// render with the size / fps / bitrate chosen in the Render window.
// startEncoder: the Render window has already started it itself
void BotPopup::startRender(bool startEncoder) {
    auto& bot = Bot::get();
    auto saved = [](char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); };
    bool useMacro = saved("r-macro", 1) && !bot.macro.inputs.empty();
    bot.autosave();
    bot.resumeAt = -1;
    if (!this->usable(useMacro)) return render::stop();
    if (startEncoder) {
        auto level = PlayLayer::get();
        auto file = useMacro ? bot.name : Bot::sanitize(std::string(level->m_level->m_levelName));
        auto res = render::start(file, saved("r-height", 720), saved("r-fps", 60), saved("r-mbps", 12),
            saved("r-audio", 1) != 0);
        if (res.isErr()) return this->refresh(res.unwrapErr());
    }
    bot.noMacro = !useMacro;
    this->restartInPlayback();
}
