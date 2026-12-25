#include "Bot.hpp"
#include "BotPopup.hpp"
#include "Renderer.hpp"
#include "Extras.hpp"
#include "Tools.hpp"
#include <Geode/modify/CCScheduler.hpp>

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/binding/PauseLayer.hpp>

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <unordered_map>

namespace {
    constexpr double kMinFrac = std::numeric_limits<float>::min();

    std::unordered_map<CheckpointObject*, CheckpointSnap> g_checkpoints;
    std::optional<CheckpointSnap> g_loaded;
    std::vector<PlayerButtonCommand> g_duringReset; // m_step: bit0 = isPlayer1

    bool isLive(GJBaseGameLayer* layer) {
        auto pl = PlayLayer::get();
        return pl && static_cast<GJBaseGameLayer*>(pl) == layer;
    }

    void inject(PlayLayer* pl, SubInput const& in) {
        auto& bot = Bot::get();
        auto p = in.player2 ? pl->m_player2 : pl->m_player1;
        if (p && (in.flags & flag::HasFix) && !counter::active() && Mod::get()->getSettingValue<bool>("frame-fix")) {
            p->m_position = CCPoint(in.x, in.y);
            p->setPosition(CCPoint(in.x, in.y));
            p->m_yVelocity = in.yVel;
            p->m_platformerXVelocity = in.xVel;
        }
        bot.injecting = true;
        pl->handleButton(in.down, in.button, !in.player2);
        bot.injecting = false;
    }

    // take every input due up to key `until`
    std::vector<SubInput> takeDue(uint64_t until) {
        auto& bot = Bot::get();
        std::vector<SubInput> due;
        if (bot.noMacro) return due;
        auto const& list = bot.macro.inputs;
        while (bot.cursor < list.size() && list[bot.cursor].key() <= until) {
            if ((list[bot.cursor].key() >> 1) < (until >> 1)) ++bot.lateInputs;
            if (!counter::active()) extras::playWindow(list[bot.cursor]);
            due.push_back(list[bot.cursor++]);
        }
        return due;
    }

    void resetCollisions(PlayerObject* p) {
        p->m_collisionLogTop->removeAllObjects();
        p->m_collisionLogBottom->removeAllObjects();
        p->m_collisionLogLeft->removeAllObjects();
        p->m_collisionLogRight->removeAllObjects();
        p->m_lastCollisionLeft = -1;
        p->m_lastCollisionRight = -1;
        p->m_lastCollisionBottom = -1;
        p->m_lastCollisionTop = -1;
    }

    void applyCbsFlags(PlayLayer* pl) {
        auto& bot = Bot::get();
        if (bot.mode != Mode::Play) return;
        if (bot.noMacro) return Bot::restoreStepFlags();
        if (counter::active()) { // our own step split does the timing
            pl->m_clickBetweenSteps = false;
            pl->m_clickOnSteps = false;
            return;
        }
        pl->m_clickBetweenSteps = bot.macro.clickBetweenSteps;
        pl->m_clickOnSteps = bot.macro.clickOnSteps;
    }
}

class $modify(BotGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void) self.setHookPriority("GJBaseGameLayer::processCommands", Priority::First);
        (void) self.setHookPriority("GJBaseGameLayer::update", Priority::First);
        (void) self.setHookPriority("GJBaseGameLayer::handleButton", Priority::Early);
    }

    struct Fields {
        CCLabelBMFont* hud = nullptr;
    };

    void update(float dt) {
        if (isLive(this)) {
            auto& bot = Bot::get();
            // drop real inputs before CBF can split the step
            if (bot.mode == Mode::Play) m_queuedButtons.clear();
            this->updateHud();

        }
        GJBaseGameLayer::update(dt);
        if (isLive(this)) {
            auto& bot = Bot::get();
            auto pl = PlayLayer::get();
            if (bot.mode == Mode::Play && bot.resumeAt >= 0 && bot.step >= bot.resumeAt && !pl->m_playerDied)
                bot.handover(pl);
        }
    }

    void updateHud() {
        auto& bot = Bot::get();
        auto& hud = m_fields->hud;
        bool show = bot.mode != Mode::Idle && !render::active() && !counter::active()
            && Mod::get()->getSettingValue<bool>("debug-hud");
        if (!hud && !show) return;
        if (!hud) {
            hud = CCLabelBMFont::create("", "chatFont.fnt");
            hud->setAnchorPoint({ 0.f, 1.f });
            hud->setPosition({ 4.f, CCDirector::get()->getWinSize().height - 4.f });
            hud->setScale(0.6f);
            hud->setOpacity(160);
            this->getParent()->addChild(hud, 100);
        }
        hud->setVisible(show);
        if (!show) return;
        auto text = bot.mode == Mode::Record
            ? fmt::format("REC  step {}  input {}", bot.step, bot.macro.inputs.size())
            : bot.resumeAt >= 0
            ? fmt::format("CONTINUE  step {} / {}", bot.step, bot.resumeAt)
            : fmt::format("PLAY  step {}  {}/{}  late {}", bot.step, bot.cursor, bot.macro.inputs.size(), bot.lateInputs);
        hud->setString(text.c_str());
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        if (isLive(this)) {
            auto& bot = Bot::get();
            bot.newTick(isHalfTick);
            render::tick();
            if (!isHalfTick) extras::step();
            auto pl = PlayLayer::get();
            if (bot.mode == Mode::Play && !pl->m_playerDied) {
                uint64_t now = (static_cast<uint64_t>(std::max<int64_t>(bot.step, 0)) << 2) | (isHalfTick ? 2u : 0u);
                for (auto const& in : takeDue(now)) inject(pl, in);
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (isLive(this)) {
            auto& bot = Bot::get();
            if (bot.mode == Mode::Play && !bot.injecting && !bot.resetting) return;
            if (bot.mode != Mode::Play) {
                if (bot.resetting)
                    g_duringReset.push_back({ static_cast<PlayerButton>(button), down, !isPlayer1, isPlayer1 ? 1 : 0, 0.0 });
                else if (!PlayLayer::get()->m_playerDied)
                    bot.record(down, button, isPlayer1);
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

// outer hook: runs before CBF. Marks the player phase and splits steps on playback
class $modify(BotPlayerOuter, PlayerObject) {
    static void onModify(auto& self) {
        (void) self.setHookPriority("PlayerObject::update", Priority::First);
        (void) self.setHookPriority("PlayerObject::updateRotation", Priority::First);
    }

    void update(float stepDelta) {
        auto& bot = Bot::get();
        auto pl = PlayLayer::get();

        if (!pl || bot.splitting) return PlayerObject::update(stepDelta);
        if (this == pl->m_player2) {
            if (!bot.skipP2) PlayerObject::update(stepDelta); // else updated inside the P1 split
            bot.syncPath(pl, 1);
            return;
        }
        if (this != pl->m_player1) return PlayerObject::update(stepDelta);

        bot.inPlayer = true;
        bot.fullDelta = stepDelta;

        std::vector<SubInput> due;
        if (bot.mode == Mode::Play && !pl->m_playerDied) {
            uint64_t now = (static_cast<uint64_t>(std::max<int64_t>(bot.step, 0)) << 2) | (bot.halfTick ? 2u : 0u) | 1u;
            due = takeDue(now);
        }

        uint8_t mask = 0;
        for (auto const& in : due) mask |= in.flags;
        bool dual = pl->m_gameState.m_isDualMode && pl->m_player2;
        bool split[2] = { (mask & flag::SplitP1) != 0, dual && (mask & flag::SplitP2) != 0 };

        if (!split[0] && !split[1]) {
            for (auto const& in : due) inject(pl, in);
            PlayerObject::update(stepDelta);
        }
        else this->playSplit(pl, stepDelta, due, split, dual);

        bot.syncPath(pl, 0);
        if (bot.skipP2) bot.syncPath(pl, 1);
        bot.inPlayer = false;
        bot.playerDone = true;
    }

    // same operation order as CBF so physics match the recording
    void playSplit(PlayLayer* pl, float stepDelta, std::vector<SubInput> const& due, bool const (&split)[2], bool dual) {
        auto& bot = Bot::get();
        PlayerObject* players[2] = { pl->m_player1, dual ? pl->m_player2 : nullptr };
        bool onGround[2] = {};
        for (int i = 0; i < 2; ++i) {
            if (!players[i]) continue;
            onGround[i] = players[i]->m_isOnGround;
            bot.lastPos[i] = players[i]->getPosition();
            bot.splitActive[i] = split[i];
        }

        bot.splitting = true;
        double prev = 0.0;
        for (size_t k = 0; k < due.size(); ++k) {
            double at = std::clamp(due[k].offset, prev, 1.0);
            float sub = stepDelta * static_cast<float>(std::max(at - prev, kMinFrac));
            for (int i = 0; i < 2; ++i) {
                auto p = players[i];
                if (!p || !split[i]) continue;
                if (i == 0) PlayerObject::update(sub);
                else p->update(sub);
                if (k == 0 && ((p->m_yVelocity < 0) ^ p->m_isUpsideDown)) p->m_isOnGround = onGround[i];
                pl->checkCollisions(p, (!p->m_isOnSlope || p->m_isDart) ? 0.f : stepDelta, true);
                p->updateRotation(sub);
                resetCollisions(p);
            }
            inject(pl, due[k]);
            prev = at;
        }

        float rest = stepDelta * static_cast<float>(std::max(1.0 - prev, kMinFrac));
        for (int i = 0; i < 2; ++i) {
            auto p = players[i];
            if (!p) continue;
            float d = split[i] ? rest : stepDelta;
            bot.rotDelta[i] = d;
            if (i == 0) PlayerObject::update(d);
            else p->update(d);
        }
        bot.splitting = false;
        bot.skipP2 = dual;
    }

    void updateRotation(float t) {
        auto& bot = Bot::get();
        auto pl = PlayLayer::get();
        if (pl && bot.mode == Mode::Play && !bot.splitting) {
            int i = this == pl->m_player1 ? 0 : this == pl->m_player2 ? 1 : -1;
            if (i >= 0 && bot.splitActive[i]) {
                PlayerObject::updateRotation(bot.rotDelta[i]);
                m_lastPosition = bot.lastPos[i];
                return;
            }
        }
        PlayerObject::updateRotation(t);
    }
};

// inner hook: runs after CBF, so every CBF substep shows up here
class $modify(BotPlayerInner, PlayerObject) {
    static void onModify(auto& self) {
        (void) self.setHookPriority("PlayerObject::update", Priority::Last);
    }

    void update(float stepDelta) {
        PlayerObject::update(stepDelta);

        auto& bot = Bot::get();
        auto pl = PlayLayer::get();
        if (!pl || bot.mode == Mode::Play || !bot.inPlayer) return;
        int i = this == pl->m_player1 ? 0 : this == pl->m_player2 ? 1 : -1;
        if (i < 0) return;
        bot.doneDelta[i] += stepDelta;
        ++bot.subCalls[i];
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        auto& bot = Bot::get();
        g_checkpoints.clear();
        bot.tainted = false;
        bot.live.clear();
        bot.livePath.clear();
        bot.armPlay = false;
        bot.resumeAt = -1;
        bot.savedStep = bot.checkpointStep = 0;
        bot.rewindTimeline(-1);
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        if (level) bot.name = Bot::sanitize(std::string(level->m_levelName));
        applyCbsFlags(this);
        return true;
    }

    void resetLevel() {
        auto& bot = Bot::get();
        g_loaded.reset();
        g_duringReset.clear();
        render::onReset();
        bot.resetting = true;
        PlayLayer::resetLevel();
        bot.resetting = false;

        if (bot.armPlay) {
            bot.armPlay = false;
            bot.mode = Mode::Play;
        }
        int64_t at = g_loaded ? g_loaded->step : -1;
        if (bot.mode == Mode::Play) bot.liveValid = false;
        else {
            if (g_loaded) {
                bot.truncateAfter(bot.target(), at, true); // drop the attempt that died
                bot.cutPath(bot.path(), at);
            }
            else {
                bot.target().clear();
                bot.path().clear();
                bot.liveValid = true;
                if (bot.mode == Mode::Record) {
                    bot.macro.clickBetweenSteps = m_clickBetweenSteps;
                    bot.macro.clickOnSteps = m_clickOnSteps;
                }
            }
        }
        bot.rewindTimeline(at);

        if (bot.mode != Mode::Play) {
            bot.step = at + 1;
            for (auto const& c : g_duringReset) bot.record(c.m_isPush, static_cast<int>(c.m_button), c.m_step != 0);
            bot.step = at;
        }
        if (bot.mode == Mode::Play || tools::modified()) bot.tainted = true;
        tools::applyAudio();
        applyCbsFlags(this);
    }

    void storeCheckpoint(CheckpointObject* cp) {
        if (cp && m_player1) {
            auto& s = g_checkpoints[cp];
            s.step = Bot::get().step;
            Bot::get().checkpointStep = s.step;
        }
        PlayLayer::storeCheckpoint(cp);
    }

    void loadFromCheckpoint(CheckpointObject* cp) {
        PlayLayer::loadFromCheckpoint(cp);
        if (auto it = g_checkpoints.find(cp); it != g_checkpoints.end()) g_loaded = it->second;
    }

    void levelComplete() {
        auto& bot = Bot::get();
        if (counter::active()) return counter::completed(); // probing: never finish the level
        if (bot.mode == Mode::Record) {
            auto res = bot.save();
            Notification::create(
                res.isOk() ? fmt::format("Saved: {}.gdr2", bot.name) : res.unwrapErr(),
                res.isOk() ? NotificationIcon::Success : NotificationIcon::Error
            )->show();
            bot.mode = Mode::Idle;
        }
        render::levelDone();
        bool testMode = m_isTestMode;
        if (bot.tainted && Mod::get()->getSettingValue<bool>("safe-mode")) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = testMode;
    }

    void onQuit() {
        auto& bot = Bot::get();
        counter::cancel();
        bot.autosave();
        bot.mode = Mode::Idle;
        bot.armPlay = false;
        bot.resumeAt = -1;
        g_checkpoints.clear();
        render::stop();
        float speed = tools::speed;
        tools::speed = 1.f;
        tools::applyAudio();
        tools::speed = speed;
        PlayLayer::onQuit();
    }
};

// after counting: pause and offer the saved session (play it, or render it)
static void showSessions() {
    auto pl = PlayLayer::get();
    if (!pl) return;
    pl->pauseGame(false);
    auto pause = CCScene::get()->getChildByType<PauseLayer>(0);
    if (!pause) return;
    auto popup = BotPopup::create(pause);
    popup->show();
    popup->openSessions();
}

class $modify(CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (counter::active() && pl && !pl->m_isPaused) {
            // not tied to the screen refresh: simulate for ~30 ms, then draw once
            auto start = std::chrono::steady_clock::now();
            do {
                CCScheduler::update(counter::stepTime());
                counter::frame(pl);
            } while (counter::active() && !pl->m_isPaused
                && std::chrono::steady_clock::now() - start < std::chrono::milliseconds(90));
            if (counter::takeDone()) showSessions();
            return;
        }
        if (render::active() && pl) {
            // video pass: one video frame of game time per displayed frame
            CCScheduler::update(render::holdGame() ? 0.f : render::fixedStep() ? 1.f / render::fps() : dt);
            render::frame(PlayLayer::get(), dt);
            return;
        }
        CCScheduler::update(pl ? dt * tools::speed : dt);
    }
};

class $modify(GJGameLevel) {
    void savePercentage(int percent, bool practice, int clicks, int attempts, bool valid) {
        if (counter::active() || (Bot::get().tainted && PlayLayer::get() && Mod::get()->getSettingValue<bool>("safe-mode"))) return;
        GJGameLevel::savePercentage(percent, practice, clicks, attempts, valid);
    }
};

class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        Bot::get().autosave();

        auto spr = CircleButtonSprite::create(CCLabelBMFont::create("BOT", "bigFont.fnt"));
        spr->setScale(0.7f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(BotPauseLayer::onBot));
        btn->setID("bot-button"_spr);

        if (auto menu = this->getChildByID("left-button-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        }
        else {
            auto own = CCMenu::create();
            own->setPosition({ 30.f, CCDirector::get()->getWinSize().height / 2 });
            own->addChild(btn);
            this->addChild(own);
        }
    }

    void onBot(CCObject*) {
        BotPopup::create(this)->show();
    }
};
