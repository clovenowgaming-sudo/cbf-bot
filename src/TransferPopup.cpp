#include "TransferPopup.hpp"
#include "Bot.hpp"

using namespace geode::prelude;

namespace {
    // asp path (UTF-8) -> std::filesystem path
    std::filesystem::path toStd(asp::fs::Path const& p) {
        auto s = p.string();
        return std::filesystem::path(std::u8string(s.begin(), s.end()));
    }

    file::FilePickOptions options() {
        file::FilePickOptions opts;
        opts.filters.push_back({ "GD Replay (*.gdr2)", { "*.gdr2" } });
        return opts;
    }
}

TransferPopup* TransferPopup::create(geode::Function<void()> onChange) {
    auto ret = new TransferPopup();
    if (ret->init(std::move(onChange))) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool TransferPopup::init(geode::Function<void()> onChange) {
    if (!Popup::init(280.f, 150.f, "GJ_square02.png")) return false;
    m_onChange = std::move(onChange);
    this->setTitle("Import / Export");

    m_info = CCLabelBMFont::create("", "chatFont.fnt");
    m_mainLayer->addChildAtPosition(m_info, Anchor::Center, { 0.f, 18.f });

    auto add = [this](char const* text, char const* bg, SEL_MenuHandler fn, float x) {
        auto spr = ButtonSprite::create(text, 80, true, "bigFont.fnt", bg, 32.f, 0.7f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, fn);
        m_buttonMenu->addChildAtPosition(btn, Anchor::Center, { x, -30.f });
    };
    add("Import", "GJ_button_02.png", menu_selector(TransferPopup::onImport), -60.f);
    add("Export", "GJ_button_03.png", menu_selector(TransferPopup::onExport), 60.f);

    auto& bot = Bot::get();
    this->say(fmt::format("{} | {} inputs in memory", bot.name, bot.macro.inputs.size()));
    return true;
}

void TransferPopup::say(std::string const& message) {
    m_info->setString(message.c_str());
    m_info->limitLabelWidth(250.f, 0.65f, 0.2f);
}

void TransferPopup::onImport(CCObject*) {
    // TaskHolder cancels the callback if the popup is destroyed
    m_picker.spawn(file::pick(file::PickMode::OpenFile, options()), [this](file::PickResult result) {
        if (result.isErr()) return this->say(result.unwrapErr());
        auto picked = std::move(result).unwrap();
        if (!picked) return; // cancelled

        auto& bot = Bot::get();
        bot.mode = Mode::Idle;
        bot.liveValid = false;
        auto res = bot.importFrom(toStd(*picked));
        if (res.isErr()) return this->say("Import failed: " + res.unwrapErr());

        this->say(fmt::format("Imported {} ({} inputs)", bot.name, bot.macro.inputs.size()));
        if (m_onChange) m_onChange();
    });
}

void TransferPopup::onExport(CCObject*) {
    auto& bot = Bot::get();
    if (bot.macro.inputs.empty()) return this->say("Load or record a macro first");

    auto opts = options();
    opts.defaultPath = asp::fs::Path(bot.name + ".gdr2");
    m_picker.spawn(file::pick(file::PickMode::SaveFile, opts), [this](file::PickResult result) {
        if (result.isErr()) return this->say(result.unwrapErr());
        auto picked = std::move(result).unwrap();
        if (!picked) return;

        auto path = toStd(*picked);
        if (!path.has_extension()) path += ".gdr2";
        auto res = Bot::get().writeTo(path);
        this->say(res.isOk() ? "Exported" : "Export failed: " + res.unwrapErr());
    });
}
