#pragma once
#include <Geode/Geode.hpp>
#include <gdr/gdr.hpp>
#include "BotAI.hpp"

using namespace geode::prelude;

inline int option(char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); }

struct BotReplay : gdr::Replay<BotReplay, gdr::Input<>> {
    BotReplay() : Replay("BotAI", 1) {}
};

// salva in <cartella della mod>/gdr2/<id>.gdr2
inline void exportGdr2(GJGameLevel* level) {
    auto dir = Mod::get()->getSaveDir();
    int id = level->m_levelID.value();
    auto events = BotAI::get().macro(dir, id);
    if (events.empty()) return Notification::create("Nessuna macro")->show();

    BotReplay replay;
    replay.author = "BotAI";
    replay.gameVersion = 22081;
    replay.framerate = 240.0;
    replay.duration = events.back().tick / 240.f;
    replay.levelInfo.id = id;
    replay.levelInfo.name = std::string(level->m_levelName);
    for (auto const& e : events)
        replay.inputs.push_back(gdr::Input<>(e.tick, 1, false, e.down));

    std::error_code ec;
    std::filesystem::create_directories(dir / "gdr2", ec);
    auto data = replay.exportData();
    bool ok = data.isOk() &&
        file::writeBinary(dir / "gdr2" / (std::to_string(id) + ".gdr2"), data.unwrap()).isOk();
    Notification::create(ok ? "GDR2 salvato" : "Errore salvataggio GDR2")->show();
}

class BotMenu : public geode::Popup {
    PauseLayer* m_pause = nullptr;
    CCMenu* m_menu = nullptr;

    CCMenuItemSpriteExtra* button(std::string const& text, float x, float y,
                                  std::function<void(ButtonSprite*)> action) {
        auto sprite = ButtonSprite::create(text.c_str());
        sprite->setScale(.6f);
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [sprite, action](auto) { action(sprite); });
        item->setPosition({x, y});
        m_menu->addChild(item);
        return item;
    }

    // pulsante che scorre tra piu valori
    void cycle(char const* name, char const* key, int def, std::vector<int> values, float x, float y) {
        auto text = [name](int v) { return std::string(name) + ": " + std::to_string(v); };
        button(text(option(key, def)), x, y, [=](ButtonSprite* sprite) {
            auto it = std::find(values.begin(), values.end(), option(key, def));
            int next = (it == values.end() || ++it == values.end()) ? values.front() : *it;
            Mod::get()->setSavedValue<int>(key, next);
            sprite->setString(text(next).c_str());
        });
    }

    void run(bool learn) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        if (pl->m_isPracticeMode) return Notification::create("Esci dalla Practice Mode")->show();
        auto dir = Mod::get()->getSaveDir();
        int id = pl->m_level->m_levelID.value();
        pl->m_isTestMode = true;   // il bot non salva record sul tuo account
        BotAI::get().safe = option("safe", 60);
        BotAI::get().window = option("window", 360);
        if (learn) BotAI::get().start(dir, id, option("jitter", 1), option("trials", 20));
        else if (!BotAI::get().play(dir, id)) return Notification::create("Nessuna macro salvata")->show();
        auto pause = m_pause;
        this->onClose(nullptr);
        pause->onRestartFull(nullptr);
    }

    bool init(PauseLayer* pause) {
        if (!Popup::init(340.f, 290.f)) return false;
        m_pause = pause;
        this->setTitle("Bot AI");
        m_menu = CCMenu::create();
        m_menu->setPosition({0.f, 0.f});
        m_mainLayer->addChild(m_menu);

        button("Impara", 90.f, 232.f, [this](auto) { run(true); });
        button("Riproduci", 250.f, 232.f, [this](auto) { run(false); });
        cycle("Vel", "speed", 10, {1, 2, 5, 10, 20, 50}, 90.f, 198.f);
        cycle("Test", "trials", 20, {5, 10, 20}, 250.f, 198.f);
        cycle("Errore tick", "jitter", 1, {0, 1, 2}, 90.f, 164.f);
        cycle("Anti mappa", "oob", 1, {0, 1}, 250.f, 164.f);
        cycle("Margine", "safe", 60, {30, 60, 120}, 90.f, 130.f);
        cycle("Finestra", "window", 360, {240, 360, 600}, 250.f, 130.f);
        cycle("Scritta", "hud", 1, {0, 1}, 90.f, 96.f);
        button("Spiegazione", 250.f, 96.f, [](auto) {
            FLAlertLayer::create(nullptr, "Cosa fanno",
                "<cy>Vel</c>: velocita mentre impara\n"
                "<cy>Test</c>: prove per ogni via (meno = piu veloce, meno sicuro)\n"
                "<cy>Errore tick</c>: sbaglio simulato nei test (0 = frame perfect)\n"
                "<cy>Anti mappa</c>: sotto il terreno = morte\n"
                "<cy>Margine</c>: tick da sopravvivere per superare l'ostacolo\n"
                "<cy>Finestra</c>: quanto prima della morte prova a cliccare\n"
                "<cy>Scritta</c>: mostra lo stato in alto\n"
                "<cy>Dimentica</c>: cancella cio che sa di questo livello",
                "OK", nullptr, 360.f)->show();
        });
        button("Stop / Stato", 90.f, 62.f, [](auto) {
            Notification::create(BotAI::get().status().c_str())->show();
            BotAI::get().stop();
        });
        button("Esporta GDR2", 250.f, 62.f, [](auto) {
            if (auto pl = PlayLayer::get()) exportGdr2(pl->m_level);
        });
        button("Dimentica livello", 170.f, 28.f, [](auto) {
            auto pl = PlayLayer::get();
            if (!pl) return;
            BotAI::get().stop();
            auto base = "level_" + std::to_string(pl->m_level->m_levelID.value());
            std::error_code ec;
            for (auto suffix : {"_locked.macro", "_best.macro", "_final.macro", "_deaths.csv"})
                std::filesystem::remove(Mod::get()->getSaveDir() / (base + suffix), ec);
            Notification::create("Memoria del livello cancellata")->show();
        });
        return true;
    }

public:
    static BotMenu* create(PauseLayer* pause) {
        auto ret = new BotMenu();
        if (ret->init(pause)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};
