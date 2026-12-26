#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include "BotAI.hpp"

using namespace geode::prelude;

static bool s_injecting = false;   // input del bot
static bool s_resetting = false;   // riavvio gia richiesto

static bool botActive() { return BotAI::get().running || BotAI::get().playback; }

static void requestReset(PlayLayer* pl) {
    if (s_resetting) return;
    s_resetting = true;
    Ref<PlayLayer> ref = pl;
    queueInMainThread([ref] {
        if (PlayLayer::get() == ref.data()) ref->resetLevel();
        s_resetting = false;
    });
}

static void finishAttempt(PlayLayer* pl, bool safe) {
    auto pos = pl->m_player1->getPosition();
    BotAI::get().endAttempt(pl->m_gameState.m_currentProgress, pos.x, pos.y,
                            pl->getCurrentPercent(), safe);
    requestReset(pl);
}

static int botSpeed() { return Mod::get()->getSavedValue<int>("speed", 5); }

// speedhack: piu tick per frame, la fisica resta a 240 TPS
class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && !pl->m_isPaused && BotAI::get().running) dt *= botSpeed();
        CCScheduler::update(dt);
    }
};

class $modify(BotBaseLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (botActive() && PlayLayer::get() && !s_injecting) return;   // ignora i tuoi click
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this && botActive()) {
            if (s_resetting) return GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            int tick = m_gameState.m_currentProgress;
            for (auto const& e : BotAI::get().poll(tick)) {
                s_injecting = true;
                this->handleButton(e.down, 1, true);
                s_injecting = false;
            }
            if (BotAI::get().passed(tick)) finishAttempt(pl, true);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        BotAI::get().stop();
        s_resetting = false;
        return PlayLayer::init(level, useReplay, dontCreateObjects);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        if (botActive()) {
            s_injecting = true;
            this->handleButton(false, 1, true);
            s_injecting = false;
            BotAI::get().beginAttempt();
        }
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (object == m_anticheatSpike || !botActive()) {
            return PlayLayer::destroyPlayer(player, object);
        }
        if (s_resetting) return;
        PlayLayer::destroyPlayer(player, object);
        if (BotAI::get().running) finishAttempt(this, false);
    }

    void levelComplete() {
        if (BotAI::get().running) Notification::create("Livello completato! Macro salvata")->show();
        BotAI::get().complete();
        PlayLayer::levelComplete();
    }

    void onQuit() {
        BotAI::get().stop();
        PlayLayer::onQuit();
    }
};

class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = CCMenu::create();
        auto size = CCDirector::get()->getWinSize();
        menu->setPosition({size.width / 2, 22.f});

        auto add = [&](char const* text, float x, auto callback) {
            auto sprite = ButtonSprite::create(text);
            sprite->setScale(.6f);
            auto button = CCMenuItemExt::createSpriteExtra(sprite, callback);
            button->setPosition({x, 0.f});
            menu->addChild(button);
        };

        auto begin = [this](bool learn) {
            auto pl = PlayLayer::get();
            if (!pl) return;
            if (pl->m_isPracticeMode) {
                Notification::create("Esci dalla Practice Mode")->show();
                return;
            }
            auto dir = Mod::get()->getSaveDir();
            int id = pl->m_level->m_levelID.value();
            pl->m_isTestMode = true;   // il bot non salva record sul tuo account
            if (learn) {
                int jitter = static_cast<int>(Mod::get()->getSettingValue<int64_t>("jitter"));
                BotAI::get().start(dir, id, jitter);
            } else if (!BotAI::get().play(dir, id)) {
                Notification::create("Nessuna macro salvata")->show();
                return;
            }
            this->onRestartFull(nullptr);   // chiude la pausa e riparte da 0
        };

        add("Impara", -150.f, [begin](auto) { begin(true); });
        add("Riproduci", -55.f, [begin](auto) { begin(false); });
        add("Stop", 45.f, [](auto) {
            Notification::create(BotAI::get().status().c_str())->show();
            BotAI::get().stop();
        });
        auto label = "Vel x" + std::to_string(botSpeed());
        add(label.c_str(), 130.f, [](CCObject* sender) {
            int v = botSpeed();
            int next = v == 1 ? 2 : v == 2 ? 5 : v == 5 ? 10 : v == 10 ? 20 : 1;
            Mod::get()->setSavedValue<int>("speed", next);
            auto item = static_cast<CCMenuItemSpriteExtra*>(sender);
            static_cast<ButtonSprite*>(item->getNormalImage())->setString(("Vel x" + std::to_string(next)).c_str());
        });
        this->addChild(menu, 20);
    }
};
