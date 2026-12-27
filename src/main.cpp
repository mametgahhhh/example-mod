#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/modify/GameObject.hpp>
#include "BotAI.hpp"
#include "BotMenu.hpp"

using namespace geode::prelude;

static bool s_injecting = false;   // input del bot
static bool s_resetting = false;   // riavvio gia richiesto
static bool s_layout = false;      // layout mode attivo in questo livello

// le decorazioni restano nel livello (gruppi e trigger funzionano) ma non si disegnano
static bool hidden(GameObject* o) { return s_layout && o->m_objectType == GameObjectType::Decoration; }

static void hideParts(GameObject* o) {
    if (o->m_colorSprite) o->m_colorSprite->setVisible(false);
    if (o->m_glowSprite) o->m_glowSprite->setVisible(false);
}

class $modify(BotObject, GameObject) {
    void setVisible(bool visible) { GameObject::setVisible(visible && !hidden(this)); }
    void setOpacity(GLubyte opacity) { GameObject::setOpacity(hidden(this) ? 0 : opacity); }
    void activateObject() {
        GameObject::activateObject();
        if (hidden(this)) { this->setVisible(false); hideParts(this); }
    }
};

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

static BotAI::Mode modeOf(PlayerObject* p) {
    return p->m_isShip ? BotAI::Ship : p->m_isBird ? BotAI::Ufo : p->m_isBall ? BotAI::Ball
         : p->m_isDart ? BotAI::Wave : p->m_isRobot ? BotAI::Robot : p->m_isSpider ? BotAI::Spider
         : p->m_isSwing ? BotAI::Swing : BotAI::Cube;
}

static void finishAttempt(PlayLayer* pl, bool safe) {
    auto pos = pl->m_player1->getPosition();
    auto& bot = BotAI::get();
    bot.dual = pl->m_gameState.m_isDualMode;
    bot.endAttempt(pl->m_gameState.m_currentProgress, pos.x, pos.y, pl->getCurrentPercent(), safe);
    int stopAt = option("stopat", 0);
    if (stopAt > 0 && bot.best() >= stopAt) {
        bot.stop();
        Notification::create("Arrivato all'obiettivo, bot fermo")->show();
    }
    requestReset(pl);
}


// speedhack: piu tick per frame, la fisica resta a 240 TPS
class $modify(BotScheduler, CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        auto& bot = BotAI::get();
        if (pl && !pl->m_isPaused && bot.running) {
            int speed = option("speed", 10);
            // checkpoint della mod: corre fin quasi al punto nuovo
            if (option("cp", 1) && pl->m_gameState.m_currentProgress < bot.checkpoint() - 60)
                speed = std::max(speed, option("turbo", 100));
            dt *= speed;
        } else if (pl && !pl->m_isPaused && bot.playback) {
            dt *= option("replayspeed", 1);
        }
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
            if (BotAI::get().running) BotAI::get().sawMode(tick, modeOf(pl->m_player1));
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

    void addObject(GameObject* object) {
        PlayLayer::addObject(object);
        if (hidden(object)) { object->setVisible(false); hideParts(object); }
    }

    void updateVisibility(float dt) {
        PlayLayer::updateVisibility(dt);
        if (!s_layout) return;
        if (m_background) m_background->setVisible(false);
        if (m_middleground) m_middleground->setVisible(false);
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
        s_layout = option("layout", 0);   // prima che vengano creati gli oggetti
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
        s_layout = false;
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
