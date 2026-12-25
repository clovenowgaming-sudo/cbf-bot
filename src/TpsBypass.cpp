// Step-count patch ported from Eclipse Menu (src/hacks/Global/TPSBypass.cpp, EPL-2.0)
// https://github.com/EclipseMenu/EclipseMenu
#include <Geode/Geode.hpp>
#include "Tools.hpp"

using namespace geode::prelude;

#ifndef GEODE_IS_ANDROID

namespace tpsbypass {
    bool sync(bool enable) { return !enable; }
}

#else

#include <Geode/modify/GJBaseGameLayer.hpp>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <vector>

namespace {
    // the game reads its step count from here while the patch is on
#ifdef GEODE_IS_ANDROID64
    uint32_t g_ticks = 0;
#else
    float g_ticks = 0.f;
#endif
    Patch* g_patch = nullptr;
    bool g_on = false;

    uint8_t* findIn(uint8_t* from, size_t range, uint8_t const* sig, size_t len) {
        for (size_t i = 0; i + len <= range; ++i)
            if (std::memcmp(from + i, sig, len) == 0) return from + i;
        return nullptr;
    }

    bool create() {
        auto func = reinterpret_cast<uintptr_t>(dlsym(RTLD_DEFAULT, "_ZN15GJBaseGameLayer6updateEf"));
        if (!func) return false;
        auto start = reinterpret_cast<uint8_t*>(func & ~uintptr_t(1));
        auto target = reinterpret_cast<uintptr_t>(&g_ticks);
        std::vector<uint8_t> bytes;
        auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) bytes.push_back(v >> (i * 8)); };

#ifdef GEODE_IS_ANDROID64
        static constexpr uint8_t sig[] = { 0x0B,0x19,0x2B,0x1E, 0x0F,0x10,0x62,0x1E, 0x00,0x10,0x2E,0x1E };
        auto at = findIn(start, 0x500, sig, sizeof(sig));
        if (!at) return false;
        // movz/movk x9, &g_ticks ; ldr w0, [x9] ; b +0x2c
        for (uint32_t hw = 0; hw < 4; ++hw) {
            uint32_t imm = static_cast<uint32_t>((target >> (hw * 16)) & 0xFFFF);
            put32((hw ? 0xF2800000u : 0xD2800000u) | (hw << 21) | (imm << 5) | 9);
        }
        put32(0xB9400120u);
        put32(0x14000000u | ((0x2C - 0x14) / 4));
#else
        static constexpr uint8_t sig[] = { 0xB7,0xEE,0xC7,0x7A, 0x27,0xEE,0x06,0x7B, 0xF7,0xEE,0xC7,0x7B, 0x17,0xEE,0x90,0x0A };
        auto at = findIn(start, 0x500, sig, sizeof(sig));
        if (!at) return false;
        at += 8;
        // movw/movt r1, &g_ticks ; ldr r0, [r1] ; nop   (Thumb-2)
        auto movImm = [&](uint8_t op, uint16_t imm) {
            bytes.push_back(op | ((imm >> 12) & 0xF));
            bytes.push_back(0xF2 | (((imm >> 11) & 1) << 2));
            bytes.push_back(imm & 0xFF);
            bytes.push_back((((imm >> 8) & 7) << 4) | 1);
        };
        movImm(0x40, target & 0xFFFF);
        movImm(0xC0, target >> 16);
        bytes.insert(bytes.end(), { 0x08, 0x68, 0x00, 0xBF });
#endif
        auto res = Mod::get()->patch(at, bytes);
        if (!res) {
            log::error("TPS bypass: {}", res.unwrapErr());
            return false;
        }
        g_patch = res.unwrap();
        g_on = true;
        return true;
    }
}

namespace tpsbypass {
    bool sync(bool enable) {
        if (enable == g_on) return true;
        if (!g_patch) return create();
        auto res = enable ? g_patch->enable() : g_patch->disable();
        if (!res) return false;
        g_on = enable;
        return true;
    }
}

class $modify(TpsGameLayer, GJBaseGameLayer) {
    struct Fields {
        double pending = 0.0; // for update()
        double extra = 0.0;   // for getModifiedDelta()
    };

    void update(float dt) {
        if (!tpsbypass::sync(tools::tps > 240.f)) tools::tps = 240.f;
        if (!g_on) return GJBaseGameLayer::update(dt);

        auto f = m_fields.self();
        f->pending += dt;
        double step = std::min(m_gameState.m_timeWarp, 1.f) / static_cast<double>(tools::tps);
        double steps = std::round(f->pending / step);
        f->pending -= steps * step;
        g_ticks = steps;
        GJBaseGameLayer::update(static_cast<float>(steps * step));
    }

    double getModifiedDelta(float dt) {
        if (!g_on) return GJBaseGameLayer::getModifiedDelta(dt);
        if (m_resumeTimer > 0) {
            --m_resumeTimer;
            dt = 0.f;
        }
        auto f = m_fields.self();
        double total = dt + f->extra;
        double step = std::min(m_gameState.m_timeWarp, 1.f) / static_cast<double>(tools::tps);
        double out = std::round(total / step) * step;
        f->extra = total - out;
        return out;
    }
};

#endif
