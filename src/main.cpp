#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include "BotAI.hpp"
#include "BotMenu.hpp"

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


// speedhack: piu tick per frame, la fisica resta a 240 TPS
class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (pl && !pl->m_isPaused && BotAI::get().running) dt *= option("speed", 10);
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
            // sotto il terreno = glitch: conta come morte
            if (BotAI::get().running && option("oob", 1) && pl->m_player1->getPositionY() < 80.f) {
                finishAttempt(pl, false);
            } else if (BotAI::get().passed(tick)) finishAttempt(pl, true);
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(BotPlayLayer, PlayLayer) {
    struct Fields { CCLabelBMFont* hud = nullptr; };

    // layout mode: nasconde solo le decorazioni, le hitbox non cambiano
    void addObject(GameObject* object) {
        if (option("layout", 0) && object->m_objectType == GameObjectType::Decoration)
            object->m_isHide = true;
        PlayLayer::addObject(object);
    }

    // scritta in alto con lo stato del bot
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& hud = m_fields->hud;
        bool show = BotAI::get().running && option("hud", 1);
        if (!hud && show) {
            hud = CCLabelBMFont::create("", "bigFont.fnt");
            auto size = CCDirector::get()->getWinSize();
            hud->setPosition({size.width / 2, size.height - 30.f});
            hud->setScale(.35f);
            this->addChild(hud, 1000);
        }
        if (!hud) return;
        hud->setVisible(show);
        if (show) hud->setString(BotAI::get().status().c_str());
    }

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
        // in attesa del riavvio si muore normalmente, senza contare due volte
        if (s_resetting) return PlayLayer::destroyPlayer(player, object);
        PlayLayer::destroyPlayer(player, object);
        if (BotAI::get().running) finishAttempt(this, false);
    }

    void levelComplete() {
        if (BotAI::get().running) Notification::create("Livello completato! Macro salvata")->show();
        bool learned = BotAI::get().running;
        BotAI::get().complete();
        if (learned && option("autogdr", 1)) exportGdr2(this->m_level);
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
        menu->setPosition({CCDirector::get()->getWinSize().width / 2, 22.f});
        auto sprite = ButtonSprite::create("Bot AI");
        sprite->setScale(.7f);
        menu->addChild(CCMenuItemExt::createSpriteExtra(sprite, [this](auto) {
            BotMenu::create(this)->show();
        }));
        this->addChild(menu, 20);
    }
};
