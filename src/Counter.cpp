// Frame window counter. For each click: move it earlier / later in time (sub-tick, using the same
// step split the playback uses), replay the level, and find where the player starts dying.
#include "Extras.hpp"
#include "Bot.hpp"
#include "Sessions.hpp"
#include <Geode/binding/PlayLayer.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

namespace {
    constexpr double kLadder[] = { 1, 2, 3, 4, 6, 8, 12, 16, 24 }; // ticks tried on each side
    constexpr int kSteps = 9;

    std::map<std::string, double> g_windows; // width in ticks
    std::vector<SubInput> g_orig;
    std::map<std::string, bool> g_gaps;                 // windows that are not one solid range
    std::vector<std::pair<double, bool>> g_checks;      // shift, expected to survive
    bool gapsWanted() { return Mod::get()->getSavedValue<bool>("hud-gaps", true); }
    bool g_active = false, g_completed = false, g_done = false;
    int64_t g_death = -1;

    size_t g_index = 0, g_pair = SIZE_MAX; // input being measured, and its release
    enum class Stage { Seek, Base, Outward, Bisect, Gaps } g_stage = Stage::Base;
    int g_side = -1, g_rung = 0, g_unknown = 0, g_probes = 0;
    double g_shift = 0, g_alive = 0, g_dead = 0, g_limit = 0, g_edge[2] = {};
    bool g_atLimit = false;

    // checkpoint placed just before the measured click, so probes don't replay the whole level
    constexpr int64_t kLead = 30; // ticks; larger than the earliest shift

    // early exit: once the free run is back on the recorded path, the rest is identical to the recording
    constexpr int kRejoinTicks = 8;
    int g_match = 0;
    bool g_onPath = false; // matched the recording at least once
    int64_t g_after = 0; // no rejoin check before every moved input has happened
    int64_t g_cp = -1, g_cpTarget = 0;
    bool g_useCp = false;
    std::chrono::steady_clock::time_point g_started;
    size_t g_doneInputs = 0;
    Ref<CCLabelBMFont> g_label;
    std::ofstream g_log;

    bool checkpointsAllowed() { return Mod::get()->getSavedValue<int>("cb-mode", 1) >= 0; } // every mode; unfaithful ones fall back

    void dropLabel() {
        if (g_label) g_label->removeFromParent();
        g_label = nullptr;
    }

    bool releases(); // defined below
    bool measured(SubInput const& in) { return releases() || in.down; }

    void showStatus() {
        auto scene = CCScene::get();
        if (!scene) return;
        if (!g_label || g_label->getParent() != scene) {
            dropLabel();
            g_label = CCLabelBMFont::create("", "bigFont.fnt");
            g_label->setPosition({ CCDirector::get()->getWinSize().width / 2, 30.f });
            scene->addChild(g_label, 1000);
        }
        int clicks = 0, ups = 0;
        for (size_t i = g_index; i < g_orig.size(); ++i) g_orig[i].down ? ++clicks : ++ups;
        size_t left = 0;
        for (size_t i = g_index; i < g_orig.size(); ++i) left += measured(g_orig[i]);
        std::string eta = "estimating time";
        if (g_doneInputs) {
            double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_started).count();
            int sec = static_cast<int>(used / g_doneInputs * left);
            eta = sec >= 60 ? fmt::format("about {}m {}s left", sec / 60, sec % 60) : fmt::format("about {}s left", sec);
        }
        g_label->setString(fmt::format("Analyzing: {} clicks, {} releases left | {}", clicks, ups, eta).c_str());
        g_label->limitLabelWidth(CCDirector::get()->getWinSize().width - 20.f, 0.45f, 0.15f);
    }

    int horizon() { return static_cast<int>(Mod::get()->getSettingValue<int64_t>("count-horizon")); }
    bool releases() { return Mod::get()->getSavedValue<bool>("cb-releases2", true); }
    double resolution() {
        static constexpr double kRes[] = { 1.0 / 8, 1.0 / 16, 1.0 / 64 };
        return kRes[std::clamp(Mod::get()->getSavedValue<int>("cb-mode", 1), 0, 2)];
    }

    double timeOf(SubInput const& in) {
        return in.frame + (in.flags & flag::HalfTick ? 0.5 : (in.flags & flag::InPlayer ? in.offset : 0.0));
    }

    void moveTo(SubInput& in, double t) {
        t = std::max(t, 0.0);
        in.frame = static_cast<uint64_t>(t);
        in.offset = t - std::floor(t);
        in.flags = (in.flags & flag::HasFix) | flag::InPlayer | flag::SplitP1 | flag::SplitP2;
    }

    std::string key(SubInput const& in) {
        return fmt::format("{} {} {} {}", in.frame, static_cast<int>(in.button), static_cast<int>(in.player2), static_cast<int>(in.down));
    }

    std::filesystem::path windowsFile() {
        auto p = Bot::get().pathFor(Bot::get().name);
        p.replace_extension(".windows");
        return p;
    }

    void finish(std::string const& message, bool ok) {
        auto& bot = Bot::get();
        g_active = false;
        g_log.close();
        dropLabel();
        bot.macro.inputs = g_orig;
        bot.mode = Mode::Idle;
        bot.liveValid = false;
        Bot::restoreStepFlags();
        auto write = [](std::filesystem::path const& file) {
            std::ofstream out(file);
            for (auto const& [k, w] : g_windows) out << k << ' ' << w << ' ' << g_gaps.count(k) << '\n';
        };
        write(windowsFile());
        if (ok) { // keep this count as a session that can be replayed or rendered later
            auto base = Bot::sanitize(bot.name) + "_count";
            std::filesystem::path path;
            std::error_code ec;
            for (int i = 1;; ++i) {
                auto stem = i == 1 ? base : fmt::format("{}_{}", base, i);
                path = SessionList::dir() / std::u8string(stem.begin(), stem.end());
                path += ".gdr2";
                if (!std::filesystem::exists(path, ec)) break;
            }
            auto res = bot.writeTo(path);
            if (res.isOk()) write(path.replace_extension(".windows"));
            else log::warn("session not saved: {}", res.unwrapErr());
        }
        Notification::create(message, ok ? NotificationIcon::Success : NotificationIcon::Error, 4.f)->show();
    }

    // how far the click can move before it would pass another input
    double limitFor(int side) {
        double t0 = timeOf(g_orig[g_index]);
        double limit = side * kLadder[kSteps - 1];
        auto clip = [&](double room) { limit = side < 0 ? std::max(limit, room) : std::min(limit, room); };
        if (side < 0) {
            clip(g_index ? timeOf(g_orig[g_index - 1]) - t0 : -t0);
            return limit;
        }
        if (g_pair == SIZE_MAX) {
            if (g_index + 1 < g_orig.size()) clip(timeOf(g_orig[g_index + 1]) - t0);
        }
        else if (g_pair + 1 < g_orig.size()) clip(timeOf(g_orig[g_pair + 1]) - t0 - 1.0);
        return limit;
    }

    void probe(PlayLayer* pl) {
        auto& bot = Bot::get();
        bot.macro.inputs = g_orig;
        moveTo(bot.macro.inputs[g_index], timeOf(g_orig[g_index]) + g_shift);
        if (g_pair != SIZE_MAX) {
            double press = timeOf(g_orig[g_index]), release = timeOf(g_orig[g_pair]);
            double earliest = press + g_shift + std::min(release - press, 1.0);
            if (earliest > release) moveTo(bot.macro.inputs[g_pair], earliest);
        }
        std::stable_sort(bot.macro.inputs.begin(), bot.macro.inputs.end(), [](SubInput const& a, SubInput const& b) {
            return a.key() != b.key() ? a.key() < b.key() : a.offset < b.offset;
        });
        g_death = -1;
        g_completed = false;
        ++g_probes;
        g_match = 0;
        g_onPath = false;
        double last = timeOf(g_orig[g_index]) + std::max(g_shift, 0.0);
        if (g_pair != SIZE_MAX && g_shift > 0) // a release that may have been pushed later
            last = std::max(last, std::min(timeOf(g_orig[g_pair]), last) + 1.0);
        g_after = static_cast<int64_t>(last) + 2;
        if (g_cp < 0) return pl->resetLevelFromStart();
        pl->resetLevel(); // practice mode: respawns at the checkpoint
        if (bot.step != g_cp) { // the respawn did not land on our checkpoint: replay from the start
            g_cp = -1;
            g_useCp = false;
            if (g_stage == Stage::Seek) g_stage = Stage::Base;
            return pl->resetLevelFromStart();
        }
        // buttons that were already down at the checkpoint stay down
        std::map<std::pair<int, bool>, bool> held;
        for (auto const& in : bot.macro.inputs)
            if (static_cast<int64_t>(in.frame) <= g_cp) held[{ in.button, in.player2 }] = in.down;
        for (auto const& [k, down] : held)
            if (down) {
                bot.injecting = true;
                pl->handleButton(true, k.first, !k.second);
                bot.injecting = false;
            }
    }

    // pick the next input to measure, starting at `from`
    bool select(size_t from) {
        for (size_t i = from; i < g_orig.size(); ++i) {
            if (!releases() && !g_orig[i].down) continue;
            g_index = i;
            g_pair = SIZE_MAX;
            if (g_orig[i].down)
                for (size_t j = i + 1; j < g_orig.size(); ++j)
                    if (!g_orig[j].down && g_orig[j].button == g_orig[i].button && g_orig[j].player2 == g_orig[i].player2) {
                        g_pair = j;
                        break;
                    }
            g_shift = 0;
            g_useCp = checkpointsAllowed();
            g_cpTarget = static_cast<int64_t>(timeOf(g_orig[i])) - kLead;
            g_stage = g_useCp && g_cpTarget > std::max<int64_t>(g_cp + 8, 0) ? Stage::Seek : Stage::Base;
            return true;
        }
        return false;
    }

    double rungShift() { // shift for the current rung, clipped to the limit
        double d = g_side * kLadder[g_rung];
        g_atLimit = std::abs(d) >= std::abs(g_limit);
        return g_atLimit ? g_limit : d;
    }

    bool startSide(int side) { // false if there is no room at all on this side
        g_side = side;
        g_limit = limitFor(side);
        if (std::abs(g_limit) < resolution()) return false;
        g_stage = Stage::Outward;
        g_rung = 0;
        g_alive = 0;
        g_shift = rungShift();
        return true;
    }

    // feed one result; returns false when this input is done (measured or not)
    bool advance(bool alive) {
        auto unmeasurable = [] { ++g_unknown; return false; };
        if (g_stage == Stage::Base) {
            if (!alive) return unmeasurable(); // playback does not survive unshifted
            return startSide(-1) ? true : unmeasurable();
        }
        if (g_stage == Stage::Gaps) {
            if (alive != g_checks.back().second) {
                g_gaps[key(g_orig[g_index])] = true;
                return false;
            }
            g_checks.pop_back();
            if (g_checks.empty()) return false;
            g_shift = g_checks.back().first;
            return true;
        }
        if (alive) {
            if (g_stage == Stage::Outward && g_atLimit) return unmeasurable(); // never died: width unknown
            g_alive = g_shift;
        }
        else g_dead = g_shift;

        if (g_stage == Stage::Outward) {
            if (alive) {
                ++g_rung;
                g_shift = rungShift();
                return true;
            }
            g_stage = Stage::Bisect;
        }
        if (std::abs(g_dead - g_alive) > resolution()) {
            g_shift = (g_dead + g_alive) / 2;
            return true;
        }
        g_edge[g_side > 0] = (g_dead + g_alive) / 2;
        if (g_side < 0) return startSide(1) ? true : unmeasurable();
        double width = g_edge[1] - g_edge[0];
        if (width < 2 * resolution()) { // every tiny shift died: a broken probe, not a real window
            g_log << "input " << g_index << " below search resolution, not counted" << std::endl;
            return unmeasurable();
        }
        g_windows[key(g_orig[g_index])] = width;
        if (!gapsWanted()) return false;
        g_checks.clear();
        for (double d = g_edge[0] + 0.75; d < g_edge[1] - 0.5; d += 1.0) // holes inside
            if (std::abs(d) > 0.5) g_checks.push_back({ d, true });
        for (double beyond : { 1.5, 3.0 }) { // islands outside
            if (g_edge[0] - beyond >= limitFor(-1)) g_checks.push_back({ g_edge[0] - beyond, false });
            if (g_edge[1] + beyond <= limitFor(1)) g_checks.push_back({ g_edge[1] + beyond, false });
        }
        if (g_checks.empty()) return false;
        g_stage = Stage::Gaps;
        g_shift = g_checks.back().first;
        return true;
    }

    int64_t endStep() {
        double latest = timeOf(g_orig[g_index]) + kLadder[kSteps - 1]; // no shift goes past this
        int64_t full = static_cast<int64_t>(latest) + horizon();
        int mode = Mod::get()->getSavedValue<int>("cb-mode", 1);
        if (mode >= 2) return full; // Precise
        int wanted = mode + 1;      // Fast: past the next input, Balanced: past the one after
        for (size_t i = g_index + 1; i < g_orig.size(); ++i) {
            if (i == g_pair || --wanted > 0) continue;
            auto until = static_cast<int64_t>(std::max(timeOf(g_orig[i]), latest)) + 30;
            return std::min(full, until);
        }
        return full;
    }
}

namespace counter {
    bool active() { return g_active; }

    int64_t forcedUntil() {
        if (!g_active) return INT64_MAX;
        double t = timeOf(g_orig[g_index]);
        return static_cast<int64_t>(std::max(0.0, std::min(t, t + g_shift)));
    }

    bool takeDone() { return std::exchange(g_done, false); }

    void begin() {
        g_orig = Bot::get().macro.inputs;
        g_windows.clear();
        g_gaps.clear();
        g_death = -1;
        g_completed = false;
        g_unknown = g_probes = 0;
        g_cp = -1;
        g_doneInputs = 0;
        g_started = std::chrono::steady_clock::now();
        g_log = std::ofstream(std::filesystem::path(Bot::root().string() + "/count_log.txt"));
        g_log << "horizon " << horizon() << " resolution " << resolution() << " releases " << releases()
              << " checkpoints " << checkpointsAllowed() << " inputs " << g_orig.size() << '\n';
        g_active = select(0);
    }

    float stepTime() { // fast-forward, but don't run far past the end of the probe
        auto left = g_stage == Stage::Seek ? g_cpTarget - Bot::get().step : endStep() - Bot::get().step + 2;
        return std::clamp(left / 240.f, 1.f / 240.f, g_stage == Stage::Seek ? 0.5f : 0.125f);
    }

    void observe(PlayLayer* pl) {
        if (!g_active || g_stage == Stage::Seek) return;
        auto& bot = Bot::get();
        auto p = pl->m_player1;
        size_t index = static_cast<size_t>(std::max<int64_t>(bot.step, 0)) * 2;
        if (!p || pl->m_gameState.m_isDualMode || bot.step < g_after || index >= bot.macro.path.size()
            || !bot.macro.path[index][0].set) {
            g_match = 0;
            return;
        }
        auto const& s = bot.macro.path[index][0];
        auto pos = p->getPosition();
        bool same = std::abs(pos.x - s.x) < 0.25f && std::abs(pos.y - s.y) < 0.25f && std::abs(p->m_yVelocity - s.yVel) < 0.01;
        g_match = same ? g_match + 1 : 0;
        if (g_match >= kRejoinTicks) g_onPath = true;
    }

    void died() {
        if (g_active && g_death < 0) g_death = Bot::get().step;
    }
    void completed() { g_completed = true; }

    void cancel() {
        if (g_active) finish("Counting stopped", false);
    }

    void frame(PlayLayer* pl) {
        if (!g_active || !pl) return;
        showStatus();
        if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);

        if (g_stage == Stage::Seek) { // run up to the next click, then drop a checkpoint
            if (g_death >= 0) { // should not happen; fall back to replaying from the start
                g_cp = -1;
                g_useCp = false;
                g_stage = Stage::Base;
                return probe(pl);
            }
            if (Bot::get().step < g_cpTarget) return;
            pl->markCheckpoint();
            g_cp = Bot::get().step;
            g_stage = Stage::Base;
            return probe(pl);
        }

        auto end = endStep();
        // only shifted runs may stop early: the unshifted run has to prove it lives to the finish line
        bool rejoined = g_stage != Stage::Base && g_match >= kRejoinTicks;
        if (!rejoined && g_death < 0 && !g_completed && Bot::get().step < end) return;
        bool alive = rejoined || !(g_death >= 0 && g_death <= end);

        // if the unshifted run dies from the checkpoint, the checkpoint is not faithful: redo from the start
        // (dying, or never getting back onto the recorded path, both mean the restore was not exact)
        bool unfaithful = !alive || (!g_onPath && !Bot::get().macro.path.empty() && !pl->m_gameState.m_isDualMode);
        if (g_stage == Stage::Base && g_cp >= 0 && unfaithful) {
            g_log << "input " << g_index << " checkpoint " << g_cp << " not exact, replaying from start" << std::endl;
            g_cp = -1;
            g_useCp = false;
            return probe(pl);
        }
        g_log << "input " << g_index << (g_orig[g_index].down ? " press" : " release")
              << " time " << timeOf(g_orig[g_index]) << " shift " << g_shift
              << (alive ? " alive" : " dead") << " death_step " << g_death << " checkpoint " << g_cp << '\n';
        if (!advance(alive)) {
            auto it = g_windows.find(key(g_orig[g_index]));
            g_log << "input " << g_index << " window_ticks " << (it == g_windows.end() ? -1.0 : it->second) << std::endl;
            ++g_doneInputs;
            if (!select(g_index + 1)) {
                g_done = !g_windows.empty();
                auto message = fmt::format("Counted {}, not measurable {}", g_windows.size(), g_unknown);
                finish(message, !g_windows.empty());
                pl->togglePracticeMode(false);
                return;
            }
        }
        probe(pl);
    }

    void loadWindows() { loadWindows(windowsFile()); }

    void loadWindows(std::filesystem::path const& file) {
        g_windows.clear();
        g_gaps.clear();
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line)) {
            std::istringstream row(line);
            uint64_t frame;
            int button, p2, down, gap = 0;
            double w;
            if (!(row >> frame >> button >> p2 >> down >> w)) continue;
            row >> gap; // older files have no gap column
            auto k = fmt::format("{} {} {} {}", frame, button, p2, down);
            g_windows[k] = w;
            if (gap) g_gaps[k] = true;
        }
    }

    bool gaps(SubInput const& in) { return g_gaps.count(key(in)) > 0; }

    double window(SubInput const& in) {
        auto it = g_windows.find(key(in));
        return it == g_windows.end() ? -1.0 : it->second;
    }

    // whole 240 Hz frames that fit inside the window
    int frames(double width) { return static_cast<int>(std::floor(width + resolution())); }
}
