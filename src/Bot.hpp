#pragma once
#include <Geode/Geode.hpp>
#include <gdr/gdr.hpp>
#include <array>
#include <filesystem>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace flag {
    constexpr uint8_t SplitP1 = 1;  // step was split for P1 while recording
    constexpr uint8_t SplitP2 = 2;
    constexpr uint8_t InPlayer = 4; // input happened inside PlayerObject::update (CBF)
    constexpr uint8_t HalfTick = 8; // vanilla Click Between Steps half tick
    constexpr uint8_t HasFix = 16;
}

// frame = physics step index (240/s), the rest is sub-step precision
struct SubInput : gdr::Input<"VNZ1"> {
    double offset = 0.0; // position inside the step, 0..1
    uint8_t flags = 0;
    float x = 0.f, y = 0.f;
    double yVel = 0.0, xVel = 0.0;

    SubInput() = default;
    SubInput(uint64_t frame, uint8_t button, bool player2, bool down)
        : Input(frame, button, player2, down) {}

    void parseExtension(binary_reader& r) override { r >> offset >> flags >> x >> y >> yVel >> xVel; }
    void saveExtension(binary_writer& w) const override { w << offset << flags << x << y << yVel << xVel; }

    // execution order: step, half tick, phase
    uint64_t key() const {
        return (frame << 2) | (flags & flag::HalfTick ? 2u : 0u) | (flags & flag::InPlayer ? 1u : 0u);
    }
};

// player state after each physics tick; playback follows it, so practice-mode physics can't drift
struct PathPoint {
    bool set = false;
    float x = 0.f, y = 0.f, rot = 0.f;
    double yVel = 0.0, xVel = 0.0;
};
using Path = std::vector<std::array<PathPoint, 2>>; // index = step * 2 + half tick

struct Macro : gdr::Replay<Macro, SubInput> {
    Path path;
    bool clickBetweenSteps = false; // vanilla flags at record time
    bool clickOnSteps = false;
    uint64_t resumeStep = 0;    // where "Continue" hands control back

    Macro() : Replay("CBFBot", 1) {}

    void parseExtension(binary_reader& r) override { r >> clickBetweenSteps >> clickOnSteps >> resumeStep;
        uint64_t count = 0;
        r >> count;
        if (count > 4'000'000) return;
        path.assign(count, {});
        for (auto& frame : path) {
            uint8_t mask = 0;
            r >> mask;
            for (int i = 0; i < 2; ++i)
                if (mask & (1 << i)) {
                    auto& p = frame[i];
                    p.set = true;
                    r >> p.x >> p.y >> p.rot >> p.yVel >> p.xVel;
                }
        }
    }
    void saveExtension(binary_writer& w) const override { w << clickBetweenSteps << clickOnSteps << resumeStep;
        w << static_cast<uint64_t>(path.size());
        for (auto const& frame : path) {
            w << static_cast<uint8_t>((frame[0].set ? 1 : 0) | (frame[1].set ? 2 : 0));
            for (auto const& p : frame)
                if (p.set) w << p.x << p.y << p.rot << p.yVel << p.xVel;
        }
    }
    bool shouldParseExtension() const override { return (botInfo.name == "CBFBot" || botInfo.name == "VinzCbfBot") && botInfo.version == 1; }
};

enum class Mode { Idle, Record, Play };

struct CheckpointSnap {
    int64_t step = -1;
};

struct Bot {
    static Bot& get();

    Mode mode = Mode::Idle;
    Macro macro;
    std::string name = "macro";

    // timeline
    int64_t step = -1;
    bool halfTick = false;
    bool inPlayer = false;   // inside P1 update
    bool playerDone = false; // P1 update already ran this tick
    bool resetting = false;
    bool injecting = false;
    bool splitting = false;
    bool tainted = false;    // a macro was played in this level
    size_t cursor = 0;

    // inputs of the current attempt while idle, so Record can be pressed mid-level
    std::vector<SubInput> live;
    bool liveValid = false;
    Path livePath;
    Path& path() { return mode == Mode::Record ? macro.path : livePath; }
    void cutPath(Path& p, int64_t atStep) { if (p.size() > static_cast<size_t>(atStep + 1) * 2) p.resize((atStep + 1) * 2); }
    void syncPath(PlayLayer* pl, int player); // record, or force, this tick's state
    bool noMacro = false;      // rendering a level with no inputs (auto levels)
    bool armPlay = false;      // playback starts at the next attempt
    int64_t resumeAt = -1;     // >= 0: replaying a macro that will be continued
    int64_t savedStep = 0;     // autosave never replaces a file with less progress
    int64_t checkpointStep = 0;
    std::vector<SubInput>& target() { return mode == Mode::Record ? macro.inputs : live; }
    int lateInputs = 0;

    // substep measurement
    float fullDelta = 0.f;
    float doneDelta[2] = {0.f, 0.f};
    int subCalls[2] = {0, 0};

    // split state during playback
    bool splitActive[2] = {false, false};
    bool skipP2 = false;
    float rotDelta[2] = {0.f, 0.f};
    cocos2d::CCPoint lastPos[2];

    void newTick(bool half);
    void rewindTimeline(int64_t toStep);
    void record(bool down, int button, bool isPlayer1);
    void truncateAfter(std::vector<SubInput>& inputs, int64_t atStep, bool release);
    void autosave();
    void handover(PlayLayer* pl); // continue: playback -> recording
    static void restoreStepFlags();
    static std::string sanitize(std::string const& levelName);
    std::string freeName(std::string const& base) const;
    static asp::fs::Path root();

    static std::filesystem::path dir();
    static asp::fs::Path aspDir();
    std::filesystem::path pathFor(std::string const& n) const;
    std::filesystem::path pathFor(std::u8string const& n) const;
    Result<> save();
    Result<> writeTo(std::filesystem::path const& path);
    Result<> importFrom(std::filesystem::path const& src);
    Result<> load();
    Result<> loadFrom(std::filesystem::path const& path);
    std::vector<std::string> list() const;
};
