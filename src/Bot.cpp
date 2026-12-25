#include "Bot.hpp"
#include "Extras.hpp"
#include <Geode/binding/GameManager.hpp>
#include <Geode/binding/GJGameLevel.hpp>
#include <Geode/binding/PlayLayer.hpp>
#include <Geode/binding/PlayerObject.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <array>

Bot& Bot::get() {
    static Bot instance;
    return instance;
}

void Bot::newTick(bool half) {
    if (!half) ++step;
    halfTick = half;
    inPlayer = playerDone = skipP2 = false;
    fullDelta = 0.f;
    for (int i = 0; i < 2; ++i) {
        doneDelta[i] = 0.f;
        subCalls[i] = 0;
        splitActive[i] = false;
    }
}

void Bot::rewindTimeline(int64_t toStep) {
    newTick(true); // reset flag per-tick tanpa menaikkan step
    halfTick = false;
    step = toStep;
    lateInputs = 0;
    auto first = static_cast<uint64_t>(toStep + 1) << 2;
    cursor = std::lower_bound(macro.inputs.begin(), macro.inputs.end(), first,
        [](SubInput const& in, uint64_t k) { return in.key() < k; }) - macro.inputs.begin();
}

void Bot::record(bool down, int button, bool isPlayer1) {
    auto pl = PlayLayer::get();
    if (!pl) return;

    int64_t frame = step;
    uint8_t flags = flag::HasFix;
    double offset = 0.0;

    if (inPlayer) {
        flags |= flag::InPlayer;
        if (halfTick) flags |= flag::HalfTick;
        if (subCalls[0] > 0) flags |= flag::SplitP1;
        if (subCalls[1] > 0) flags |= flag::SplitP2;
        int ref = subCalls[0] > 0 ? 0 : 1;
        if (subCalls[ref] > 0 && fullDelta > 0.f)
            offset = std::clamp<double>(doneDelta[ref] / fullDelta, 0.0, 1.0);
    }
    else if (playerDone) frame = step + 1; // arrived after physics: applies to the next step
    else if (halfTick) flags |= flag::HalfTick;

    SubInput in(static_cast<uint64_t>(std::max<int64_t>(frame, 0)), static_cast<uint8_t>(button), !isPlayer1, down);
    in.offset = offset;
    in.flags = flags;
    if (auto p = isPlayer1 ? pl->m_player1 : pl->m_player2) {
        auto pos = p->getPosition();
        in.x = pos.x;
        in.y = pos.y;
        in.yVel = p->m_yVelocity;
        in.xVel = p->m_platformerXVelocity;
    }
    target().push_back(in);
}

void Bot::syncPath(PlayLayer* pl, int player) {
    auto p = player ? pl->m_player2 : pl->m_player1;
    if (!p || step < 0 || pl->m_playerDied) return;
    size_t index = static_cast<size_t>(step) * 2 + (halfTick ? 1 : 0);

    if (mode != Mode::Play) {
        auto& out = path();
        if (index >= out.size()) out.resize(index + 1);
        auto pos = p->getPosition();
        out[index][player] = { true, pos.x, pos.y, p->getRotation(), p->m_yVelocity, p->m_platformerXVelocity };
        return;
    }
    if (noMacro) return;
    if (step >= counter::forcedUntil()) { // free running: watch for the recorded path
        if (player == 0 && counter::active()) counter::observe(pl);
        return;
    }
    if (index >= macro.path.size()) return;
    if (!Mod::get()->getSettingValue<bool>("frame-fix")) return;
    auto const& s = macro.path[index][player];
    if (!s.set) return;
    p->m_position = CCPoint(s.x, s.y);
    p->setPosition(CCPoint(s.x, s.y));
    p->setRotation(s.rot);
    p->m_yVelocity = s.yVel;
    p->m_platformerXVelocity = s.xVel;
}

void Bot::truncateAfter(std::vector<SubInput>& inputs, int64_t atStep, bool release) {
    std::erase_if(inputs, [atStep](SubInput const& in) {
        return static_cast<int64_t>(in.frame) > atStep;
    });
    if (!release) return;

    // release buttons still "held" at the checkpoint;
    // if the finger is still down the game sends a new press afterwards
    std::array<std::array<bool, 4>, 2> held{};
    for (auto const& in : inputs) held[in.player2][in.button & 3] = in.down;
    for (int p = 0; p < 2; ++p)
        for (int b = 1; b < 4; ++b)
            if (held[p][b])
                inputs.emplace_back(static_cast<uint64_t>(atStep + 1), static_cast<uint8_t>(b), p == 1, false);
}

static asp::fs::Path pickRoot() {
    auto fallback = Mod::get()->getSaveDir();
#ifdef GEODE_IS_ANDROID
    // visible in any file manager; fall back if the launcher can't write there
    std::string shared = "/storage/emulated/0/Download/CBFBot";
    std::error_code ec;
    std::filesystem::create_directories(shared + "/macros", ec);
    auto probe = shared + "/macros/.probe";
    if (std::ofstream(probe) << "ok") {
        std::filesystem::remove(probe, ec);
        // bring over macros saved by older versions
        for (auto const& e : std::filesystem::directory_iterator(fallback.string() + "/macros", ec)) {
            std::error_code copyErr;
            std::filesystem::copy_file(e.path(), std::filesystem::path(shared + "/macros") / e.path().filename(),
                std::filesystem::copy_options::skip_existing, copyErr);
        }
        return asp::fs::Path(shared);
    }
#endif
    return fallback;
}

asp::fs::Path Bot::root() {
    static auto path = pickRoot();
    return path;
}

std::string Bot::sanitize(std::string const& levelName) {
    std::string out;
    for (unsigned char c : levelName)
        out += (c >= 0x80 || std::isalnum(c) || c == ' ' || c == '-' || c == '_') ? static_cast<char>(c) : '_';
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out.empty() ? "macro" : out;
}

std::string Bot::freeName(std::string const& base) const {
    std::error_code ec;
    auto candidate = base;
    for (int i = 2; std::filesystem::exists(pathFor(candidate), ec); ++i)
        candidate = base + "_" + std::to_string(i);
    return candidate;
}

void Bot::autosave() {
    if (mode != Mode::Record || macro.inputs.empty() || step < savedStep) return;
    if (!Mod::get()->getSettingValue<bool>("autosave")) return;
    auto res = save();
    if (res.isErr()) log::warn("autosave failed: {}", res.unwrapErr());
}

void Bot::restoreStepFlags() {
    auto pl = PlayLayer::get();
    if (!pl) return;
    auto cbf = Loader::get()->getLoadedMod("syzzi.click_between_frames");
    bool cbfOn = cbf && !cbf->getSettingValue<bool>("soft-toggle");
    auto gm = GameManager::get();
    pl->m_clickOnSteps = !cbfOn && gm->getGameVariable("0176");
    pl->m_clickBetweenSteps = !cbfOn && gm->getGameVariable("0177");
}

void Bot::handover(PlayLayer* pl) {
    // still in Play mode here, so nothing below can wipe the macro
    resumeAt = -1;
    if (!pl->m_isPracticeMode) pl->togglePracticeMode(true);
    pl->markCheckpoint();
    truncateAfter(macro.inputs, step, false);
    cutPath(macro.path, step);
    std::array<std::array<bool, 4>, 2> held{};
    for (auto const& in : macro.inputs) held[in.player2][in.button & 3] = in.down;
    mode = Mode::Record;
    savedStep = step;
    checkpointStep = step;
    inPlayer = false;
    playerDone = true;
    for (int p = 0; p < 2; ++p)
        for (int b = 1; b < 4; ++b)
            if (held[p][b]) pl->handleButton(false, b, p == 0); // recorded like a normal release
    pl->pauseGame(false);
    Notification::create("Recording continues. Resume when ready", NotificationIcon::Success)->show();
}

asp::fs::Path Bot::aspDir() {
    return root() / "macros";
}

std::filesystem::path Bot::dir() {
    // string() is UTF-8; go through char8_t so non-ASCII paths work on Windows
    auto utf8 = aspDir().string();
    std::filesystem::path d(std::u8string(utf8.begin(), utf8.end()));
    std::error_code ec;
    std::filesystem::create_directories(d, ec);
    return d;
}

std::filesystem::path Bot::pathFor(std::string const& n) const {
    return pathFor(std::u8string(n.begin(), n.end()));
}

std::filesystem::path Bot::pathFor(std::u8string const& n) const {
    return dir() / (n + u8".gdr2");
}

Result<> Bot::writeTo(std::filesystem::path const& path) {
    if (macro.inputs.empty()) return Err("Macro is empty");

    std::stable_sort(macro.inputs.begin(), macro.inputs.end(),
        [](SubInput const& a, SubInput const& b) { return a.key() < b.key(); });

    auto pl = PlayLayer::get();
    if (mode == Mode::Record && pl && !pl->m_hasCompletedLevel)
        macro.resumeStep = std::max<int64_t>(pl->m_playerDied ? checkpointStep : step, 0);

    macro.author = std::string(GameManager::get()->m_playerName);
    macro.duration = macro.inputs.back().frame / (macro.framerate > 0 ? macro.framerate : 240.0);

    auto res = macro.exportData(path);
    if (res.isErr()) return Err(res.unwrapErr());
    return Ok();
}

Result<> Bot::save() {
    if (name.empty()) return Err("Macro name is empty");
    auto res = writeTo(pathFor(name));
    if (res.isOk() && mode == Mode::Record) savedStep = std::max<int64_t>(step, 0);
    return res;
}

Result<> Bot::importFrom(std::filesystem::path const& src) {
    // validate before copying anything into the macro folder
    auto check = Macro::importData(src);
    if (check.isErr()) return Err(check.unwrapErr());

    auto u8 = src.stem().u8string();
    std::string base(u8.begin(), u8.end());
    if (base.empty()) base = "imported";

    std::error_code ec;
    auto target = base;
    for (int i = 2; std::filesystem::exists(pathFor(std::u8string(target.begin(), target.end())), ec); ++i)
        target = base + "_" + std::to_string(i);

    std::filesystem::copy_file(src, pathFor(std::u8string(target.begin(), target.end())), ec);
    if (ec) return Err("Copy failed: " + ec.message());

    name = target;
    return load();
}

Result<> Bot::load() {
    auto res = loadFrom(pathFor(name));
    if (res.isOk()) counter::loadWindows();
    return res;
}

Result<> Bot::loadFrom(std::filesystem::path const& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return Err("File not found");

    auto res = Macro::importData(path);
    if (res.isErr()) return Err(res.unwrapErr());
    macro = std::move(res).unwrap();

    // GDR only orders by frame, restore sub-step order here
    std::stable_sort(macro.inputs.begin(), macro.inputs.end(), [](SubInput const& a, SubInput const& b) {
        return a.key() != b.key() ? a.key() < b.key() : a.offset < b.offset;
    });
    cursor = 0;
    return Ok();
}

std::vector<std::string> Bot::list() const {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(dir(), ec))
        if (e.path().extension() == ".gdr2")
            {
            auto stem = e.path().stem().u8string();
            out.emplace_back(stem.begin(), stem.end());
        }
    std::sort(out.begin(), out.end());
    return out;
}
