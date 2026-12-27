#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <gdr/gdr.hpp>
#include <algorithm>
#include <array>
#include "BotAI.hpp"

using namespace geode::prelude;

inline int option(char const* key, int def) { return Mod::get()->getSavedValue<int>(key, def); }

struct BotReplay : gdr::Replay<BotReplay, gdr::Input<>> {
    BotReplay() : Replay("BotAI", 1) {}
};

// salva <id>.gdr2 nella cartella scelta (se non si puo, in quella della mod)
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

    auto data = replay.exportData();
    if (!data.isOk()) return Notification::create("Errore GDR2")->show();
    auto bytes = data.unwrap();
    auto name = std::to_string(id) + ".gdr2";
    auto write = [&](std::filesystem::path const& folder) {
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        return file::writeBinary(folder / name, bytes).isOk();
    };
    if (write(Mod::get()->getSettingValue<std::filesystem::path>("gdr2-folder")))
        return Notification::create("GDR2 salvato nella tua cartella")->show();
    bool ok = write(dir / "gdr2");
    Notification::create(ok ? "Cartella non scrivibile: salvato in quella della mod" : "Errore salvataggio GDR2")->show();
}

class BotMenu : public geode::Popup {
    PauseLayer* m_pause = nullptr;
    std::array<CCMenu*, 4> m_tabs{};
    std::array<ButtonSprite*, 4> m_tabSprites{};
    int m_current = 0;

    CCMenuItemSpriteExtra* button(CCMenu* menu, char const* text, char const* texture, float x, float y,
                                  float scale, std::function<void(ButtonSprite*)> action) {
        auto sprite = ButtonSprite::create(text, "bigFont.fnt", texture, 1.f);
        sprite->setScale(scale);
        auto item = CCMenuItemExt::createSpriteExtra(sprite, [sprite, action](auto) { action(sprite); });
        item->setPosition({x, y});
        menu->addChild(item);
        return item;
    }

    // riga: nome a sinistra, valore da toccare a destra
    void option_(int tab, int slot, char const* name, char const* key, int def, std::vector<int> values,
                 bool onOff = false) {
        float x = slot % 2 ? 235.f : 30.f, y = 172.f - 30.f * (slot / 2);
        auto label = CCLabelBMFont::create(name, "bigFont.fnt");
        label->setAnchorPoint({0.f, .5f});
        label->setPosition({x, y});
        label->limitLabelWidth(105.f, .4f, .1f);
        m_tabs[tab]->addChild(label);
        auto text = [onOff](int v) { return onOff ? std::string(v ? "SI" : "NO") : std::to_string(v); };
        button(m_tabs[tab], text(option(key, def)).c_str(), "GJ_button_04.png", x + 145.f, y, .55f,
               [=](ButtonSprite* sprite) {
            auto it = std::find(values.begin(), values.end(), option(key, def));
            int next = (it == values.end() || ++it == values.end()) ? values.front() : *it;
            Mod::get()->setSavedValue<int>(key, next);
            sprite->setString(text(next).c_str());
        });
    }

    void help(int tab, char const* body) {
        std::string copy = body;
        button(m_tabs[tab], "?", "GJ_button_02.png", 415.f, 22.f, .6f, [copy](auto) {
            FLAlertLayer::create(nullptr, "Aiuto", copy, "OK", nullptr, 360.f)->show();
        });
    }

    void select(int tab) {
        m_current = tab;
        for (int i = 0; i < 4; ++i) {
            m_tabs[i]->setVisible(i == tab);
            m_tabSprites[i]->updateBGImage(i == tab ? "GJ_button_02.png" : "GJ_button_05.png");
        }
    }

    void run(bool learn) {
        auto pl = PlayLayer::get();
        if (!pl) return;
        if (pl->m_isPracticeMode) return Notification::create("Esci dalla Practice Mode")->show();
        auto dir = Mod::get()->getSaveDir();
        int id = pl->m_level->m_levelID.value();
        pl->m_isTestMode = true;   // il bot non salva record sul tuo account
        auto& bot = BotAI::get();
        bot.safe = option("safe", 60);
        bot.window = option("window", 360);
        bot.maxGen = option("maxgen", 5);
        bot.clicks = option("clicks", 3);
        bot.hold = option("hold", 120);
        bot.autoMode = option("automode", 1);
        bot.human = option("human", 1);
        bot.logDeaths = option("log", 1);
        bot.pop = option("pop", 50);
        bot.elite = std::min(option("elite", 10), option("pop", 50) / 2);
        if (learn) bot.start(dir, id, option("jitter", 1), option("trials", 20));
        else if (!bot.play(dir, id)) return Notification::create("Nessuna macro salvata")->show();
        auto pause = m_pause;
        this->onClose(nullptr);
        pause->onRestartFull(nullptr);
    }

    void forget() {
        auto pl = PlayLayer::get();
        if (!pl) return;
        BotAI::get().stop();
        auto base = "level_" + std::to_string(pl->m_level->m_levelID.value());
        std::error_code ec;
        for (auto suffix : {"_locked.macro", "_best.macro", "_final.macro", "_dead.macro", "_deaths.csv"})
            std::filesystem::remove(Mod::get()->getSaveDir() / (base + suffix), ec);
        Notification::create("Memoria del livello cancellata")->show();
    }

    bool init(PauseLayer* pause) {
        if (!Popup::init(440.f, 270.f)) return false;
        m_pause = pause;
        this->setTitle("Bot AI");

        auto card = CCScale9Sprite::create("square02b_001.png");
        card->setContentSize({420.f, 190.f});
        card->setColor({0, 0, 0});
        card->setOpacity(80);
        card->setPosition({220.f, 102.f});
        m_mainLayer->addChild(card);

        auto bar = CCMenu::create();
        bar->setPosition({0.f, 0.f});
        m_mainLayer->addChild(bar);
        char const* names[] = {"Inizio", "Bot", "Click", "File"};
        for (int i = 0; i < 4; ++i) {
            m_tabs[i] = CCMenu::create();
            m_tabs[i]->setPosition({0.f, 0.f});
            m_mainLayer->addChild(m_tabs[i]);
            auto item = button(bar, names[i], "GJ_button_05.png", 70.f + 100.f * i, 217.f, .6f,
                               [this, i](auto) { select(i); });
            m_tabSprites[i] = static_cast<ButtonSprite*>(item->getNormalImage());
        }

        option_(0, 0, "Velocita", "speed", 10, {1, 2, 5, 10, 20, 50, 100, 200});
        option_(0, 1, "Velocita replay", "replayspeed", 1, {1, 2, 5});
        option_(0, 2, "Checkpoint", "cp", 1, {0, 1}, true);
        option_(0, 3, "Turbo", "turbo", 100, {60, 100, 200, 500, 1000});
        option_(0, 4, "Scritta", "hud", 1, {0, 1}, true);
        option_(0, 5, "Layout", "layout", 0, {0, 1}, true);
        button(m_tabs[0], "Impara", "GJ_button_01.png", 80.f, 45.f, .8f, [this](auto) { run(true); });
        button(m_tabs[0], "Riproduci", "GJ_button_02.png", 210.f, 45.f, .8f, [this](auto) { run(false); });
        button(m_tabs[0], "Stop", "GJ_button_06.png", 325.f, 45.f, .8f, [](auto) {
            Notification::create(BotAI::get().status().c_str())->show();
            BotAI::get().stop();
        });
        help(0, "<cy>Checkpoint</c>: corre fino al punto nuovo\n<cy>Turbo</c>: velocita di quella corsa\n"
                "<cy>Layout</c>: nasconde le decorazioni (esci e rientra)\n<cy>Stop</c>: ferma e mostra lo stato");

        option_(1, 0, "Test per via", "trials", 20, {5, 10, 20});
        option_(1, 1, "Errore tick", "jitter", 1, {0, 1, 2});
        option_(1, 2, "Margine", "safe", 60, {30, 60, 120});
        option_(1, 3, "Finestra", "window", 360, {240, 360, 600});
        option_(1, 4, "Indietro dopo", "maxgen", 5, {2, 5, 10, 15});
        option_(1, 5, "Popolazione", "pop", 50, {20, 50, 100});
        option_(1, 6, "Migliori", "elite", 10, {5, 10, 20});
        option_(1, 7, "Anti mappa", "oob", 1, {0, 1}, true);
        option_(1, 8, "Fermati al %", "stopat", 0, {0, 25, 50, 75});
        help(1, "<cy>Errore tick</c>: 0 tiene i frame perfect\n<cy>Margine</c>: quanto sopravvivere dopo l'ostacolo\n"
                "<cy>Finestra</c>: quanto prima della morte cliccare\n<cy>Indietro dopo</c>: generazioni prima di cambiare il click di prima");

        option_(2, 0, "Click umani", "human", 1, {0, 1}, true);
        option_(2, 1, "Auto modo", "automode", 1, {0, 1}, true);
        option_(2, 2, "Click per prova", "clicks", 3, {1, 3, 6, 10});
        option_(2, 3, "Tenuta max", "hold", 120, {30, 60, 120, 240});
        help(2, "<cy>Click umani</c>: niente spam e tocchi non troppo brevi; se si blocca li permette\n"
                "<cy>Auto modo</c>: click adatti a wave, ship, ufo...\n<cy>Tenuta max</c>: in tick (240 = 1 secondo)");

        option_(3, 0, "Auto GDR2", "autogdr", 1, {0, 1}, true);
        option_(3, 1, "Log morti", "log", 1, {0, 1}, true);
        button(m_tabs[3], "Esporta GDR2", "GJ_button_01.png", 115.f, 130.f, .7f, [](auto) {
            if (auto pl = PlayLayer::get()) exportGdr2(pl->m_level);
        });
        button(m_tabs[3], "Scegli cartella", "GJ_button_02.png", 320.f, 130.f, .7f, [](auto) {
            geode::openSettingsPopup(Mod::get());
        });
        button(m_tabs[3], "Dimentica livello", "GJ_button_06.png", 115.f, 80.f, .7f, [this](auto) { forget(); });
        button(m_tabs[3], "Reset opzioni", "GJ_button_05.png", 320.f, 80.f, .7f, [this](auto) {
            for (auto key : {"speed", "trials", "jitter", "oob", "safe", "window", "hud", "layout", "maxgen",
                             "clicks", "hold", "autogdr", "cp", "turbo", "automode", "pop", "elite",
                             "replayspeed", "stopat", "log", "human"})
                Mod::get()->getSaveContainer().erase(key);
            this->onClose(nullptr);
        });
        help(3, "<cy>Scegli cartella</c>: dove salvare il GDR2");

        select(0);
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
