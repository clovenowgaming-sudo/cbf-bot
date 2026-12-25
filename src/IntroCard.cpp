#include "IntroCard.hpp"
#include "Bot.hpp"
#include "Extras.hpp"
#include <Geode/binding/GameLevelManager.hpp>
#include <Geode/binding/GameManager.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <algorithm>

using namespace geode::prelude;

namespace intro {
    bool wanted() {
        auto& bot = Bot::get();
        return Mod::get()->getSavedValue<bool>("hud-intro", true); // every render
    }

    CCNode* make() {
        auto win = CCDirector::get()->getWinSize();
        auto card = CCNode::create();
        card->addChild(CCLayerColor::create({ 0, 0, 0, 255 }, win.width, win.height));

        auto text = [&](std::string const& s, float x, float y, float anchorX, float scale, float maxWidth, ccColor3B color) {
            auto label = CCLabelBMFont::create(s.c_str(), "bigFont.fnt");
            label->setAnchorPoint({ anchorX, 0.5f });
            label->setPosition({ x, y });
            label->limitLabelWidth(maxWidth, scale, 0.05f);
            label->setColor(color);
            card->addChild(label);
        };

        std::string level = Bot::get().name, creator, player = GameManager::get()->m_playerName;
        if (auto pl = PlayLayer::get()) {
            level = std::string(pl->m_level->m_levelName);
            creator = std::string(pl->m_level->m_creatorName);
            if (pl->m_level->m_levelType == GJLevelType::Main) creator = "RobTop";
            else if (creator.empty())
                creator = std::string(GameLevelManager::get()->userNameForUserID(pl->m_level->m_userID.value()));
        }
        if (creator.empty()) creator = player;

        float left = win.width * 0.04f, width = win.width * 0.5f;
        ccColor3B main = { 135, 135, 135 }, faint = { 70, 70, 70 };
        text("CBFBot frame count", 4.f, win.height - 6.f, 0.f, 0.2f, width, main);
        text(level, left, win.height * 0.79f, 0.f, 1.1f, width, main);
        text("by " + creator, left, win.height * 0.70f, 0.f, 1.1f, width, main);
        text("Count by", left, win.height * 0.50f, 0.f, 1.1f, width, main);
        text(player, left, win.height * 0.41f, 0.f, 1.1f, width, main);
        text("@240Hz sub-frame", left, win.height * 0.31f, 0.f, 1.1f, width, main);
        text("(Precision is not Difficulty)", left, win.height * 0.10f, 0.f, 0.6f, width, faint);
        text("Press = circle, release = diamond", left, win.height * 0.04f, 0.f, 0.5f, width, main);

        struct Row { char const* name; int from, to; ccColor3B color; };
        static Row const rows[] = {
            { "17-24", 17, 24, { 130, 75, 130 } }, { "13-16", 13, 16, { 95, 70, 130 } },
            { "9-12", 9, 12, { 65, 65, 130 } },    { "7-8", 7, 8, { 75, 100, 130 } },
            { "5-6", 5, 6, { 75, 130, 75 } },      { "4", 4, 4, { 130, 130, 130 } },
            { "3", 3, 3, { 130, 130, 65 } },       { "2", 2, 2, { 130, 90, 45 } },
            { "0-1", 0, 1, { 130, 45, 45 } },
        };
        float right = win.width * 0.96f, legend = win.width * 0.42f, line = win.height / 19.f;
        text("240Hz \"Frames\"", right, win.height - line * 0.6f, 1.f, 0.55f, legend, main);
        for (int i = 0; i < 9; ++i) {
            auto const& r = rows[i];
            float y = win.height - line * (1.6f + i * 2.f);
            auto hz = r.from ? fmt::format("<{:.1f}Hz", 240.0 / r.from) : std::string(">120Hz");
            text(fmt::format("{} Frames ({})", r.name, hz), right, y, 1.f, 0.55f, legend, r.color);
            // N frames means N whole frames fit: from N up to (not including) N+1
            text(fmt::format("({:.1f} to <{:.1f}ms)", r.from * 1000.0 / 240, (r.to + 1) * 1000.0 / 240),
                right, y - line, 1.f, 0.5f, legend, r.color);
        }
        return card;
    }

    void preview() {
        auto win = CCDirector::get()->getWinSize();
        auto popup = FLAlertLayer::create("Intro card", "", "Close");
        auto card = make();
        card->setScale(0.8f);
        card->setPosition({ win.width * 0.1f, win.height * 0.16f });
        popup->m_mainLayer->addChild(card, 100);
        popup->show();
    }
}
