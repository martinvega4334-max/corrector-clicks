#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace geode::prelude;

// Grabación: grupos de 3 números (tick al pulsar, tick al soltar, tecla)
static std::vector<int> g_rec;
static size_t g_next = 0; // evita usar dos veces el mismo click grabado

struct Pending { int press; int release; bool released; bool sent; int hold; };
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
                    g_pending[key] = {target, 0, false, false, hold};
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
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        g_rec.clear();
        g_pending.clear();
        g_next = 0;
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        g_rec = Mod::get()->getSavedValue<std::vector<int>>(keyFor(this));
        return true;
    }

    void resetLevel() {
        g_pending.clear();
        PlayLayer::resetLevel();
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
