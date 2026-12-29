#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace geode::prelude;

// Grabación: grupos de 3 números (tick al pulsar, tick al soltar, tecla)
static std::vector<int> g_rec;
static size_t g_next = 0; // evita usar dos veces el mismo click grabado

struct Pending { int press; int release; bool released; bool sent; int hold; int shift; };
static std::map<int, Pending> g_pending;

static std::string keyFor(PlayLayer* pl) {
    int id = pl->m_level->m_levelID.value();
    if (id != 0) return "rec-" + std::to_string(id);
    return "rec-local-" + std::string(pl->m_level->m_levelName);
}

static void save(PlayLayer* pl) {
    Mod::get()->setSavedValue(keyFor(pl), g_rec);
}

static bool recording(PlayLayer* pl) {
    return pl->m_isPracticeMode && Mod::get()->getSettingValue<bool>("grabar");
}

// Muestra en pantalla cuántos ticks se movió el click
static void showCorrection(PlayLayer* pl, int shift) {
    if (!Mod::get()->getSettingValue<bool>("mostrar")) return;
    pl->m_uiLayer->removeChildByID("aviso"_spr);
    auto text = "Corregido +" + std::to_string(shift) + " ticks";
    auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
    auto size = CCDirector::get()->getWinSize();
    label->setPosition({size.width / 2, size.height - 40});
    label->setScale(0.45f);
    label->setID("aviso"_spr);
    label->runAction(CCSequence::create(
        CCDelayTime::create(0.5f), CCFadeOut::create(0.3f), CCRemoveSelf::create(), nullptr));
    pl->m_uiLayer->addChild(label, 100);
}

// Punto azul: donde diste el click. Punto rojo: donde se aplicó
static void drawMark(PlayLayer* pl, int key, ccColor4F color, float radius) {
    if (!Mod::get()->getSettingValue<bool>("mostrar")) return;
    auto player = key % 2 == 1 ? pl->m_player1 : pl->m_player2;
    if (!player) return;
    auto draw = static_cast<CCDrawNode*>(pl->m_objectLayer->getChildByID("puntos"_spr));
    if (!draw) {
        draw = CCDrawNode::create();
        draw->setID("puntos"_spr);
        pl->m_objectLayer->addChild(draw, 10000);
    }
    draw->drawDot(player->getPosition(), radius, color);
}

class $modify(ClickBase, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto pl = PlayLayer::get();
        if (!pl || static_cast<GJBaseGameLayer*>(pl) != this)
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);

        int now = static_cast<int>(m_gameState.m_currentProgress);
        int key = button * 2 + (isPlayer1 ? 1 : 0);

        if (recording(pl)) {
            if (down) {
                g_rec.insert(g_rec.end(), {now, -1, key});
            } else {
                for (int i = static_cast<int>(g_rec.size()) - 3; i >= 0; i -= 3) {
                    if (g_rec[i + 2] == key && g_rec[i + 1] < 0) { g_rec[i + 1] = now; break; }
                }
            }
            save(pl);
        } else if (Mod::get()->getSettingValue<bool>("activado")) {
            auto it = g_pending.find(key);
            if (down && it == g_pending.end()) {
                int window = static_cast<int>(Mod::get()->getSettingValue<int64_t>("ticks"));
                for (size_t i = g_next; i + 2 < g_rec.size(); i += 3) {
                    int target = g_rec[i];
                    if (g_rec[i + 2] != key || target < now) continue;
                    if (target - now > window) break;
                    g_next = i + 3;
                    if (target == now) break;
                    int hold = g_rec[i + 1] < 0 ? 1 : std::max(1, g_rec[i + 1] - target);
                    g_pending[key] = {target, 0, false, false, hold, target - now};
                    drawMark(pl, key, {0.f, 0.4f, 1.f, 1.f}, 6.f);
                    return; // click adelantado: se retiene
                }
            } else if (!down && it != g_pending.end()) {
                if (!it->second.sent) {
                    // soltó antes de que saliera: se usa la duración grabada
                    it->second.released = true;
                    return;
                }
                g_pending.erase(it);
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto pl = PlayLayer::get();
        if (pl && static_cast<GJBaseGameLayer*>(pl) == this) {
            int now = static_cast<int>(m_gameState.m_currentProgress);
            for (auto it = g_pending.begin(); it != g_pending.end();) {
                auto& p = it->second;
                int key = it->first;
                if (!p.sent && now >= p.press) {
                    GJBaseGameLayer::handleButton(true, key / 2, key % 2);
                    p.sent = true;
                    showCorrection(pl, p.shift);
                    drawMark(pl, key, {1.f, 0.1f, 0.1f, 1.f}, 4.5f);
                    p.release = now + p.hold;
                } else if (p.sent && p.released && now >= p.release) {
                    GJBaseGameLayer::handleButton(false, key / 2, key % 2);
                    it = g_pending.erase(it);
                    continue;
                }
                ++it;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        g_rec.clear();
        g_pending.clear();
        g_next = 0;
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        g_rec = Mod::get()->getSavedValue<std::vector<int>>(keyFor(this));
        return true;
    }

    void resetLevel() {
        g_pending.clear();
        PlayLayer::resetLevel();
        // borra los puntos del intento anterior
        if (auto marks = m_objectLayer->getChildByID("puntos"_spr)) marks->removeFromParent();
        g_next = 0;
        if (!recording(this)) return;
        // borra lo grabado después del punto de reaparición
        int now = static_cast<int>(m_gameState.m_currentProgress);
        size_t keep = 0;
        while (keep + 2 < g_rec.size() && g_rec[keep] < now) keep += 3;
        g_rec.resize(keep);
        save(this);
    }
};

// Botón en el menú de pausa para abrir los ajustes
class $modify(AfterflamPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = this->getChildByID("right-button-menu");
        if (!menu) return;
        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("AF"), this, menu_selector(AfterflamPause::onAfterflam));
        button->setID("ajustes"_spr);
        menu->addChild(button);
        menu->updateLayout();
    }

    void onAfterflam(CCObject*) {
        openSettingsPopup(Mod::get());
    }
};
