#include "Extras.hpp"
#include "Bot.hpp"
#include <Geode/binding/FMODAudioEngine.hpp>
#include <Geode/binding/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>

namespace {
    uint64_t g_steps = 0, g_hitSteps = 0, g_deaths = 0;
    bool g_hit = false, g_wasHit = false;
    float g_flash = 0.f;
    cocos2d::ccColor3B g_flashColor;

    // buckets and colours used by frame window videos (window size in ticks)
    struct Bucket { char const* name; int upTo; ccColor3B color; };
    constexpr int kBuckets = 9;
    Bucket const kBucket[kBuckets] = {
        { "0-1:", 1, { 255, 90, 90 } },    { "2:", 2, { 255, 180, 90 } },   { "3:", 3, { 255, 255, 130 } },
        { "4:", 4, { 255, 255, 255 } },    { "5-6:", 6, { 150, 255, 150 } }, { "7-8:", 8, { 150, 200, 255 } },
        { "9-12:", 12, { 135, 135, 255 } }, { "13-16:", 16, { 190, 140, 255 } }, { "17-24:", 24, { 255, 145, 255 } },
    };
    int bucketOf(int window) {
        for (int i = 0; i < kBuckets; ++i)
            if (window <= kBucket[i].upTo) return i;
        return -1;
    }
}

namespace extras {
    void step() {
        ++g_steps;
        if (g_hit) ++g_hitSteps;
        if (g_hit && !g_wasHit) ++g_deaths;
        g_wasHit = g_hit;
        g_hit = false;
    }

    void flash(int r, int g, int b) {
        g_flash = 1.f;
        g_flashColor = ccc3(r, g, b);
    }

    void reset() {
        g_flash = 0.f;
        g_steps = g_hitSteps = g_deaths = 0;
        g_hit = g_wasHit = false;
    }

    // bundled window sounds (by Exiled_Shade); anything above 6 frames uses 6f
    void playWindow(SubInput const& in) {
        double w = counter::window(in);
        if (w < 0 || !sfx()) return;
        auto path = Mod::get()->getResourcesDir().string() + fmt::format("/{}f.mp3", std::clamp(counter::frames(w), 0, 6));
        float volume = Mod::get()->getSavedValue<int>("cb-volume", 85) / 100.f;
        FMODAudioEngine::get()->playEffect(path, 1.f, 0.f, volume);
    }
}

class $modify(ExtrasLayer, PlayLayer) {
    struct Fields {
        CCDrawNode* trail = nullptr;
        CCLabelBMFont* text = nullptr;
        CCPoint last;
        int segments = 0;
        bool hasLast = false;
        bool hitboxShown = false;
        CCNode* panel = nullptr;
        CCNode* marks = nullptr;
        CCDrawNode* border = nullptr;
        CCLabelBMFont* counts[9] = {};
        CCLabelBMFont* ms = nullptr;
        CCLabelBMFont* hz = nullptr;
        CCLabelBMFont* percent = nullptr;
        CCLabelBMFont* score = nullptr;
        CCLabelBMFont* custom = nullptr;
        size_t marked = 0;
    };

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object != m_anticheatSpike) {
            if (counter::active()) counter::died();
            else if (extras::noclip()) {
                g_hit = true;
                extras::flash(255, 40, 40);
                Bot::get().tainted = true;
                return;
            }
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        extras::reset();
        auto f = m_fields.self();
        f->hasLast = false;
        f->segments = 0;
        if (f->trail) f->trail->clear();
        if (f->marks) f->marks->removeAllChildren();
        f->marked = 0;
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        this->drawHitboxes();
        this->drawTrail();
        this->drawLabels();
        this->drawWindows();
        this->drawBorder(dt);
    }

    void drawBorder(float dt) {
        auto f = m_fields.self();
        bool on = Mod::get()->getSavedValue<bool>("x-borders", false) && g_flash > 0.f && !counter::active();
        if (!f->border) {
            if (!on) return;
            f->border = CCDrawNode::create();
            this->addChild(f->border, 999);
        }
        f->border->clear();
        if (!on) return;
        auto win = CCDirector::get()->getWinSize();
        auto color = ccc4f(g_flashColor.r / 255.f, g_flashColor.g / 255.f, g_flashColor.b / 255.f, 0.9f * g_flash);
        CCPoint corner[] = { ccp(0, 0), ccp(win.width, 0), ccp(win.width, win.height), ccp(0, win.height) };
        for (int i = 0; i < 4; ++i) f->border->drawSegment(corner[i], corner[(i + 1) % 4], 4.f, color);
        g_flash -= dt * 5.f;
    }

    void buildPanel() {
        auto f = m_fields.self();
        auto win = CCDirector::get()->getWinSize();
        f->panel = CCNode::create();
        this->addChild(f->panel, 1000);
        auto text = [&](char const* s, float x, float y, float anchorX, float scale, ccColor3B color) {
            auto label = CCLabelBMFont::create(s, "bigFont.fnt");
            label->setAnchorPoint({ anchorX, 0.5f });
            label->setPosition({ x, y });
            label->setScale(scale);
            label->setColor(color);
            f->panel->addChild(label);
            return label;
        };
        for (int i = 0; i < kBuckets; ++i) {
            float y = win.height - 12.f - i * 15.f;
            text(kBucket[i].name, 5.f, y, 0.f, 0.4f, kBucket[i].color);
            f->counts[i] = text("0", 66.f, y, 0.f, 0.4f, kBucket[i].color);
        }
        f->ms = text("", win.width - 5.f, win.height - 14.f, 1.f, 0.5f, { 255, 255, 255 });
        f->hz = text("", win.width - 5.f, win.height - 30.f, 1.f, 0.35f, { 255, 255, 255 });
        f->percent = text("", 5.f, 30.f, 0.f, 0.55f, { 255, 255, 255 });
        f->score = text("", 5.f, 13.f, 0.f, 0.5f, { 255, 255, 255 });
        // the player's own text, directly under the window rows
        f->custom = text("", 5.f, win.height - 12.f - kBuckets * 15.f - 4.f, 0.f, 0.4f, { 255, 255, 255 });
    }

    // ring at the spot where a counted click happened
    void mark(SubInput const& in, double window, ccColor3B color) {
        auto f = m_fields.self();
        if (!f->marks) {
            f->marks = CCNode::create();
            m_objectLayer->addChild(f->marks, 10000);
        }
        CCPoint ring[24];
        int sides = in.down ? 24 : 4; // press = circle, release = diamond
        float radius = in.down ? 7.f : 8.f;
        for (int i = 0; i < sides; ++i) {
            float a = i * 6.2831853f / sides;
            ring[i] = ccp(in.x + std::cos(a) * radius, in.y + std::sin(a) * radius);
        }
        auto node = CCDrawNode::create();
        node->drawPolygon(ring, sides, ccc4f(0.f, 0.f, 0.f, 0.f), 2.f,
            ccc4f(color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f));
        f->marks->addChild(node);
        auto label = CCLabelBMFont::create(fmt::format("{:.3f}{}", window * 1000.0 / 240.0, counter::gaps(in) ? " -" : "").c_str(), "bigFont.fnt");
        label->setAnchorPoint({ 1.f, 0.5f });
        label->setPosition({ in.x - 9.f, in.y });
        label->setScale(0.25f);
        label->setColor(color);
        f->marks->addChild(label);
    }

    void drawWindows() {
        auto f = m_fields.self();
        auto& bot = Bot::get();
        auto const& list = bot.macro.inputs;
        bool show = bot.mode == Mode::Play && !bot.noMacro && !counter::active()
            && std::any_of(list.begin(), list.end(), [](SubInput const& in) { return counter::window(in) >= 0; });
        if (f->panel) f->panel->setVisible(show);
        if (!show) return;
        if (!f->panel) this->buildPanel();

        auto on = [](char const* key) { return Mod::get()->getSavedValue<bool>(key, true); };
        int count[kBuckets] = {};
        double last = -1.0, score = 0.0;
        bool lastGaps = false;
        int total[kBuckets] = {};
        size_t done = std::min(bot.cursor, list.size());
        for (size_t i = 0; i < list.size(); ++i) {
            double w = counter::window(list[i]);
            if (w < 0) continue;
            int frames = counter::frames(w);
            if (int t = bucketOf(frames); t >= 0) ++total[t];
            if (i >= done) continue;
            last = w;
            lastGaps = counter::gaps(list[i]);
            if (w > 0) score += 240.0 / w;
            int b = bucketOf(frames);
            if (b < 0) continue;
            ++count[b];
            if (i >= f->marked) {
                auto color = kBucket[b].color;
                if (on("hud-circles")) this->mark(list[i], w, color);
                extras::flash(color.r, color.g, color.b);
            }
        }
        f->marked = done;

        for (auto child : f->panel->getChildrenExt()) child->setVisible(on("hud-counters"));
        for (int i = 0; i < kBuckets; ++i) f->counts[i]->setString(fmt::format("{}", count[i]).c_str());

        // ms / Hz: top right, or directly under the window rows
        auto win = CCDirector::get()->getWinSize();
        bool under = Mod::get()->getSavedValue<bool>("hud-msunder", false);
        float below = win.height - 12.f - kBuckets * 15.f - 4.f;
        f->ms->setAnchorPoint({ under ? 0.f : 1.f, 0.5f });
        f->hz->setAnchorPoint({ under ? 0.f : 1.f, 0.5f });
        f->ms->setPosition(under ? ccp(5.f, below) : ccp(win.width - 5.f, win.height - 14.f));
        f->hz->setPosition(under ? ccp(5.f, below - 14.f) : ccp(win.width - 5.f, win.height - 30.f));
        f->custom->setPosition({ 5.f, under ? below - 29.f : below });

        auto note = Mod::get()->getSavedValue<std::string>("hud-text", "");
        f->custom->setString(note.c_str());
        f->custom->limitLabelWidth(170.f, 0.4f, 0.1f);
        f->custom->setVisible(!note.empty() && on("hud-counters"));

        bool any = last > 0 && on("hud-last");
        double ms = any ? last * 1000.0 / 240.0 : 0.0;
        f->ms->setString(any ? fmt::format("{:.3f} MS{}", ms, lastGaps ? " -" : "").c_str() : "");
        f->hz->setString(any ? fmt::format("{} Hz", static_cast<int>(1000.0 / ms)).c_str() : "");
        f->ms->setVisible(any);
        f->hz->setVisible(any);
        if (any) {
            int b = bucketOf(counter::frames(last));
            f->ms->setColor(b < 0 ? ccc3(255, 255, 255) : kBucket[b].color);
        }

        // percent: tightest inputs cleared; score: sum of the Hz of every cleared input
        // uses the tightest bucket this level actually has (0-1 when there are frame perfects)
        int hardest = 0;
        while (hardest < kBuckets - 1 && !total[hardest]) ++hardest;
        double percent = total[hardest] ? std::floor(10000.0 * count[hardest] / total[hardest]) / 100.0 : 0.0;
        f->percent->setString(fmt::format("{:.2f}%", percent).c_str());
        f->score->setString(fmt::format("{:.2f}", score).c_str());
        f->percent->setVisible(on("hud-percent"));
        f->score->setVisible(on("hud-percent"));
    }

    void drawHitboxes() {
        auto f = m_fields.self();
        bool on = extras::hitbox();
        if (!m_debugDrawNode || (!on && !f->hitboxShown)) return;
        m_isDebugDrawEnabled = on;
        m_debugDrawNode->setVisible(on);
        if (on) this->updateDebugDraw();
        else m_debugDrawNode->clear();
        f->hitboxShown = on;
    }

    void drawTrail() {
        auto f = m_fields.self();
        if (!extras::trail() || !m_player1 || !m_objectLayer) {
            if (f->trail) f->trail->clear();
            f->hasLast = false;
            return;
        }
        if (!f->trail) {
            f->trail = CCDrawNode::create();
            m_objectLayer->addChild(f->trail, 9999);
        }
        auto now = m_player1->getPosition();
        if (f->hasLast && !m_playerDied) {
            if (++f->segments > 4000) { // keep the node small on long levels
                f->trail->clear();
                f->segments = 0;
            }
            f->trail->drawSegment(f->last, now, 1.f, ccc4f(0.2f, 1.f, 0.4f, 0.9f));
        }
        f->last = now;
        f->hasLast = true;
    }

    void drawLabels() {
        auto f = m_fields.self();
        if (!extras::labels()) {
            if (f->text) f->text->setVisible(false);
            return;
        }
        if (!f->text) {
            f->text = CCLabelBMFont::create("", "bigFont.fnt");
            f->text->setAnchorPoint({ 0.f, 1.f });
            f->text->setScale(0.3f);
            f->text->setOpacity(210);
            f->text->setPosition({ 5.f, CCDirector::get()->getWinSize().height * 0.33f });
            this->addChild(f->text, 1000);
        }
        f->text->setVisible(true);

        auto& bot = Bot::get();
        auto const& list = bot.mode == Mode::Play ? bot.macro.inputs : bot.target();
        size_t done = bot.mode == Mode::Play ? std::min(bot.cursor, list.size()) : list.size();
        int presses = 0, lastSecond = 0, gap = -1, window = -1, perfects = 0;
        int64_t previous = -1;
        for (size_t i = 0; i < done; ++i) {
            auto const& in = list[i];
            double width = counter::window(in);
            if (width >= 0) {
                window = counter::frames(width);
                if (window <= 1) ++perfects;
            }
            if (!in.down) continue;
            ++presses;
            auto frame = static_cast<int64_t>(in.frame);
            if (previous >= 0) gap = frame - previous;
            previous = frame;
            if (frame > bot.step - 240) ++lastSecond;
        }
        double accuracy = g_steps ? 100.0 * (g_steps - g_hitSteps) / g_steps : 100.0;
        auto text = fmt::format("Frame: {}\nClicks: {}  CPS: {}\nGap: {}\nWindow: {}\nFrame perfects: {}\nAccuracy: {:.2f}%  Deaths: {}",
            std::max<int64_t>(bot.step, 0), presses, lastSecond,
            gap < 0 ? "-" : fmt::format("{}f", gap), window < 0 ? "-" : fmt::format("{}f", window),
            perfects, accuracy, g_deaths);
        f->text->setString(text.c_str());
    }
};
