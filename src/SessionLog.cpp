#include "SessionLog.hpp"
#include "TriggerPreview.hpp"

#include <Geode/modify/ArtTriggerGameObject.hpp>
#include <Geode/modify/CameraTriggerGameObject.hpp>
#include <Geode/modify/CountTriggerGameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/EventLinkTrigger.hpp>
#include <Geode/modify/ItemTriggerGameObject.hpp>
#include <Geode/modify/RandTriggerGameObject.hpp>
#include <Geode/modify/SequenceTriggerGameObject.hpp>
#include <Geode/modify/SpawnTriggerGameObject.hpp>
#include <Geode/modify/TimerTriggerGameObject.hpp>
#include <Geode/modify/TransformTriggerGameObject.hpp>
#include <Geode/modify/TriggerControlGameObject.hpp>

#include <ctime>
#include <filesystem>
#include <fstream>

using namespace geode::prelude;

namespace sylen {
    namespace {
        constexpr int MAX_LINES = 4000;  // triggers written out per preview, so files stay small
        constexpr size_t KEEP_FILES = 10;

        std::string clock(char const* format) {
            auto now = std::time(nullptr);
            auto local = *std::localtime(&now);
            char text[64];
            std::strftime(text, sizeof(text), format, &local);
            return text;
        }

        std::string groupsOf(GameObject* object) {
            if (object->m_groupCount <= 0 || !object->m_groups) return "none";
            std::string text;
            for (int i = 0; i < object->m_groupCount && i < 10; i++) {
                if (i) text += ",";
                text += std::to_string((*object->m_groups)[i]);
            }
            return text;
        }
    }

    std::string triggerName(int id) {
        static std::unordered_map<int, char const*> const names {
            {31, "Start position"},
            {32, "Trail on"},
            {33, "Trail off"},
            {899, "Color"},
            {901, "Move"},
            {1006, "Pulse"},
            {1007, "Alpha"},
            {1049, "Toggle"},
            {1268, "Spawn"},
            {1346, "Rotate"},
            {1347, "Follow"},
            {1520, "Shake"},
            {1585, "Animate"},
            {1595, "Touch"},
            {1611, "Count"},
            {1612, "Hide player"},
            {1613, "Show player"},
            {1616, "Stop"},
            {1811, "Instant Count"},
            {1812, "On Death"},
            {1814, "Follow Player Y"},
            {1815, "Collision"},
            {1817, "Pickup"},
            {1818, "BG effect on"},
            {1819, "BG effect off"},
            {1912, "Random"},
            {1913, "Camera Zoom"},
            {1914, "Static Camera"},
            {1916, "Camera Offset"},
            {1917, "Reverse"},
            {1932, "Player Control"},
            {1934, "Song"},
            {1935, "Time Warp"},
            {2015, "Camera Rotate"},
            {2016, "Camera Guide"},
            {2062, "Camera Edge"},
            {2066, "Gravity"},
            {2067, "Scale"},
            {2068, "Advanced Random"},
            {2899, "Options"},
            {2900, "Rotate Gameplay"},
            {2901, "Gameplay Offset"},
            {2903, "Gradient"},
            {2925, "Camera Mode"},
            {2999, "Edit Middleground"},
            {3006, "Area Move"},
            {3007, "Area Rotate"},
            {3008, "Area Scale"},
            {3009, "Area Fade"},
            {3010, "Area Tint"},
            {3011, "Edit Area Move"},
            {3012, "Edit Area Rotate"},
            {3013, "Edit Area Scale"},
            {3014, "Edit Area Fade"},
            {3015, "Edit Area Tint"},
            {3016, "Advanced Follow"},
            {3017, "Enter Move"},
            {3018, "Enter Rotate"},
            {3019, "Enter Scale"},
            {3020, "Enter Fade"},
            {3021, "Enter Tint"},
            {3022, "Teleport"},
            {3023, "Enter Stop"},
            {3024, "Area Stop"},
            {3029, "Change BG"},
            {3030, "Change Ground"},
            {3031, "Change Middleground"},
            {3032, "Keyframe"},
            {3033, "Keyframe Animation"},
            {3600, "End"},
            {3602, "SFX"},
            {3603, "Edit SFX"},
            {3604, "Event"},
            {3605, "Edit Song"},
            {3606, "BG Speed"},
            {3607, "Sequence"},
            {3608, "Spawn Particle"},
            {3609, "Instant Collision"},
            {3612, "Middleground Speed"},
            {3613, "UI"},
            {3614, "Time"},
            {3615, "Time Event"},
            {3617, "Time Control"},
            {3618, "Reset"},
            {3619, "Item Edit"},
            {3620, "Item Compare"},
            {3641, "Persistent Item"},
            {3655, "Object Control"},
            {3660, "Edit Advanced Follow"},
            {3661, "Re-Target Advanced Follow"},
            {3662, "Link Visible"},
        };
        if (auto it = names.find(id); it != names.end()) return it->second;
        if (id >= 2904 && id <= 2924) return fmt::format("Shader {}", id);
        return fmt::format("Object {}", id);
    }

    SessionLog& SessionLog::get() {
        static SessionLog log;
        return log;
    }

    void SessionLog::open() {
        if (m_file.is_open() || m_failed) return;
        // This is the folder that the folder button on the mod's settings page opens
        std::error_code error;
        std::filesystem::path folder = std::filesystem::path(Mod::get()->getConfigDir().native()) / "logs";
        std::filesystem::create_directories(folder, error);

        std::vector<std::filesystem::path> old;
        for (auto const& entry : std::filesystem::directory_iterator(folder, error)) {
            auto name = entry.path().filename().u8string();
            if (name.starts_with(u8"Preview ") && name.ends_with(u8".txt")) old.push_back(entry.path());
        }
        std::sort(old.begin(), old.end()); // names start with the date
        while (old.size() >= KEEP_FILES) {
            std::filesystem::remove(old.front(), error);
            old.erase(old.begin());
        }

        m_file.open(folder / ("Preview " + clock("%Y-%m-%d %H.%M.%S") + ".txt"));
        if (!m_file) {
            m_failed = true;
            log::warn("Session log: couldn't make the file");
            return;
        }

        auto win = CCDirector::get()->getWinSize();
        m_file << "SylenPaws Essentials preview log\n"
            << "Mod " << Mod::get()->getVersion().toVString() << ", Geode " << Loader::get()->getVersion().toVString()
            << ", " << clock("%Y-%m-%d %H:%M") << ", view " << win.width << "x" << win.height << "\n"
            << "Times inside a preview are seconds into the song.\n\nOther mods that are on:\n";
        for (auto mod : Loader::get()->getAllMods()) {
            if (mod->isLoaded() && mod != Mod::get()) m_file << "  " << mod->getID() << " " << mod->getVersion().toVString() << "\n";
        }
        m_file << std::endl;
    }

    void SessionLog::line(std::string const& text) {
        this->open();
        if (m_file) m_file << text << "\n";
    }

    void SessionLog::event(std::string const& text) {
        this->line("[" + clock("%H:%M:%S") + "] " + text);
        if (m_file) m_file.flush();
    }

    void SessionLog::beginRun() {
        if (m_running) this->endRun();
        m_running = true;
        m_frame = m_written = m_skipped = 0;
        m_triggerCounts.clear();
        m_watched.clear();
        m_lastTrigger = {nullptr, -1};
        m_secondStart = std::chrono::steady_clock::now();
        m_secondFrames = m_secondSteps = 0;
        m_secondWork = m_worstWork = m_secondStepWork = 0.f;
        m_worstBehind = 0.0;

        if (!m_earlier.empty()) {
            std::string text = "  Triggers before the starting point:";
            for (auto& [name, count] : m_earlier) text += fmt::format(" {} x{},", name, count);
            text.pop_back();
            this->line(text);
        }
        m_earlier.clear();
    }

    void SessionLog::trigger(EffectGameObject* object, int step, double time, int uniqueID) {
        // Some triggers pass the call on to the basic one, so it arrives twice
        std::pair<void*, int> now {object, step};
        if (now == m_lastTrigger) return;
        m_lastTrigger = now;

        auto name = triggerName(object->m_objectID);
        if (m_catchingUp) {
            m_earlier[name]++;
            return;
        }
        if (!m_running) return;
        m_triggerCounts[name]++;
        if (m_written >= MAX_LINES) {
            m_skipped++;
            return;
        }
        m_written++;
        std::string text = fmt::format(
            "  {:8.3f}  {} at x {:.0f} y {:.0f}, target group {}, center group {}, duration {:.2f}, own groups {}",
            time, name, object->m_positionX, object->m_positionY, object->m_targetGroupID, object->m_centerGroupID,
            object->m_duration, groupsOf(object)
        );
        if (auto area = typeinfo_cast<EnterEffectObject*>(object)) {
            text += fmt::format(
                ", length {}, offset {}/{}, move {} at {} deg, scale {:.2f}/{:.2f}",
                area->m_length, area->m_offset, area->m_offsetY, area->m_moveDistance, area->m_moveAngle,
                area->m_areaScaleX, area->m_areaScaleY
            );
        }
        if (object->m_isSpawnTriggered) text += ", spawned";
        this->line(text);
    }

    void SessionLog::frame(PlayLayer* copy, double time, double behind, int steps, float workMs, float stepMs) {
        if (!m_running) return;
        m_frame++;
        m_secondFrames++;
        m_secondSteps += steps;
        m_secondWork += workMs;
        m_secondStepWork += stepMs;
        m_worstWork = std::max(m_worstWork, workMs);
        m_worstBehind = std::max(m_worstBehind, behind);
        auto pulse = FMODAudioEngine::get()->m_pulse1;
        m_quietest = std::min(m_quietest, pulse);
        m_loudest = std::max(m_loudest, pulse);
        m_pulsing = 0;

        // Something that jumps back and forth between frames is twitching. Smooth
        // movement keeps going the same way for many frames.
        int count = std::min(copy->m_activeObjectsCount, static_cast<int>(copy->m_activeObjects.size()));
        for (int i = 0; i < count; i++) {
            auto object = copy->m_activeObjects[i];
            if (object && object->m_usesAudioScale && !object->m_hasNoAudioScale) m_pulsing++;
            if (!object || object->m_groupCount <= 0) continue;
            // Following all of them is slow in big levels. One in eight is enough to notice a problem.
            if (reinterpret_cast<uintptr_t>(object) / 64 % 8) continue;
            CCPoint position {static_cast<float>(object->m_positionX), static_cast<float>(object->m_positionY)};
            auto [it, isNew] = m_watched.try_emplace(object);
            auto& seen = it->second;
            if (!isNew && seen.lastFrame == m_frame - 1) {
                auto moved = position - seen.position;
                float dot = moved.x * seen.moved.x + moved.y * seen.moved.y;
                float size = std::sqrt(moved.x * moved.x + moved.y * moved.y);
                float before = std::sqrt(seen.moved.x * seen.moved.x + seen.moved.y * seen.moved.y);
                if (size > 4.f && before > 4.f && dot < -.5f * size * before) {
                    seen.flips++;
                    seen.biggest = std::max(seen.biggest, size);
                }
                seen.moved = moved;
            }
            else {
                seen.moved = CCPoint{0.f, 0.f};
            }
            seen.position = position;
            seen.lastFrame = m_frame;
        }

        if (std::chrono::steady_clock::now() - m_secondStart >= std::chrono::seconds(1)) this->second(copy, time);
    }

    void SessionLog::second(PlayLayer* copy, double time) {
        auto now = std::chrono::steady_clock::now();
        double passed = std::chrono::duration<double>(now - m_secondStart).count();
        auto& state = copy->m_gameState;
        this->line(fmt::format(
            "  {:8.3f}  -- {:.0f} fps, preview took {:.1f} ms a frame (worst {:.1f}, triggers {:.1f}), {} steps, worst gap to the song {:.0f} ms, "
            "{} objects on screen, {} area-moved, camera zoom {:.2f}, "
            "{} pulsing objects, music pulse {:.2f} to {:.2f}",
            time, m_secondFrames / std::max(passed, .001), m_secondWork / std::max(m_secondFrames, 1), m_worstWork,
            m_secondStepWork / std::max(m_secondFrames, 1),
            m_secondSteps, m_worstBehind * 1000.0, copy->m_activeObjectsCount, copy->m_areaObjectsIndex, state.m_cameraZoom,
            m_pulsing, m_quietest, m_loudest
        ));
        m_quietest = 10.f;
        m_loudest = 0.f;
        if (m_file) m_file.flush();
        m_secondStart = now;
        m_secondFrames = m_secondSteps = 0;
        m_secondWork = m_worstWork = m_secondStepWork = 0.f;
        m_worstBehind = 0.0;
    }

    void SessionLog::endRun() {
        if (!m_running) return;
        m_running = false;

        std::string text = "  Triggers played:";
        for (auto& [name, count] : m_triggerCounts) text += fmt::format(" {} x{},", name, count);
        if (m_triggerCounts.empty()) text += " none";
        else text.pop_back();
        if (m_skipped) text += fmt::format(" ({} not written out one by one)", m_skipped);
        this->line(text);

        std::vector<std::pair<GameObject*, Watched>> twitchy;
        int lost = 0;
        for (auto& [object, seen] : m_watched) {
            if (seen.flips >= 4) twitchy.emplace_back(object, seen);
            if (!std::isfinite(seen.position.x) || !std::isfinite(seen.position.y)) lost++;
        }
        std::sort(twitchy.begin(), twitchy.end(), [](auto& a, auto& b) { return a.second.flips > b.second.flips; });
        this->line(fmt::format("  Objects that twitched: {} of {}. Objects without a valid position: {}", twitchy.size(), m_watched.size(), lost));
        for (size_t i = 0; i < std::min<size_t>(twitchy.size(), 25); i++) {
            auto& [object, seen] = twitchy[i];
            this->line(fmt::format(
                "    object {} built at x {:.0f} y {:.0f}, last at x {:.0f} y {:.0f}, groups {}: {} jumps back, biggest {:.1f}",
                object->m_objectID, object->m_startPosition.x, object->m_startPosition.y,
                seen.position.x, seen.position.y, groupsOf(object), seen.flips, seen.biggest
            ));
        }
        m_watched.clear();
        this->line("");
        if (m_file) m_file.flush();
    }
}

using sylen::SessionLog;
using sylen::TriggerPreview;

#define SYLEN_LOG_TRIGGER(Class)                                                                   \
    class $modify(Class) {                                                                         \
        void triggerObject(GJBaseGameLayer* layer, int uniqueID, std::vector<int> const* remapKeys) { \
            if (TriggerPreview::insideCopy()) {                                                    \
                auto& state = layer->m_gameState;                                                  \
                SessionLog::get().trigger(this, state.m_commandIndex, state.m_levelTime, uniqueID); \
            }                                                                                      \
            Class::triggerObject(layer, uniqueID, remapKeys);                                      \
        }                                                                                          \
    };

SYLEN_LOG_TRIGGER(EffectGameObject)
SYLEN_LOG_TRIGGER(ArtTriggerGameObject)
SYLEN_LOG_TRIGGER(CameraTriggerGameObject)
SYLEN_LOG_TRIGGER(CountTriggerGameObject)
SYLEN_LOG_TRIGGER(EventLinkTrigger)
SYLEN_LOG_TRIGGER(ItemTriggerGameObject)
SYLEN_LOG_TRIGGER(RandTriggerGameObject)
SYLEN_LOG_TRIGGER(SequenceTriggerGameObject)
SYLEN_LOG_TRIGGER(SpawnTriggerGameObject)
SYLEN_LOG_TRIGGER(TimerTriggerGameObject)
SYLEN_LOG_TRIGGER(TransformTriggerGameObject)
SYLEN_LOG_TRIGGER(TriggerControlGameObject)
