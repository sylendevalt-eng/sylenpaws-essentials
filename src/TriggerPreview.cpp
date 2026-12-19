#include "TriggerPreview.hpp"
#include "SessionLog.hpp"

#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

namespace sylen {
    namespace {
        int s_depth = 0;
        TriggerPreview* s_preview = nullptr;

        // While this exists, the game believes the copy is the open level. When it
        // goes away, everything shared is put back exactly as it was.
        class Sandbox {
            GameManager* m_gm = GameManager::get();
            FMODAudioEngine* m_audio = FMODAudioEngine::get();
            PlayLayer* m_play = m_gm->m_playLayer;
            LevelEditorLayer* m_edit = m_gm->m_levelEditorLayer;
            GJBaseGameLayer* m_game = m_gm->m_gameLayer;
            bool m_editorEnabled = m_gm->m_editorEnabled;
            bool m_metering = m_audio->m_metering;
            float m_pulse1 = m_audio->m_pulse1;
            float m_pulse2 = m_audio->m_pulse2;
            float m_pulse3 = m_audio->m_pulse3;
            bool m_visualizer = m_audio->m_showAudioVisualizer;

        public:
            Sandbox(PlayLayer* copy) {
                s_depth++;
                m_gm->m_playLayer = copy;
                m_gm->m_gameLayer = copy;
                m_gm->m_levelEditorLayer = nullptr;
                m_gm->m_editorEnabled = false;
            }
            ~Sandbox() {
                m_gm->m_playLayer = m_play;
                m_gm->m_levelEditorLayer = m_edit;
                m_gm->m_gameLayer = m_game;
                m_gm->m_editorEnabled = m_editorEnabled;
                m_audio->m_metering = m_metering;
                m_audio->m_pulse1 = m_pulse1;
                m_audio->m_pulse2 = m_pulse2;
                m_audio->m_pulse3 = m_pulse3;
                m_audio->m_showAudioVisualizer = m_visualizer;
                s_depth--;
            }
            Sandbox(Sandbox const&) = delete;
            Sandbox& operator=(Sandbox const&) = delete;
        };

        // Getting to a spot late in a big level takes seconds, and the song would play
        // on meanwhile. The preview would then be behind and have to start over.
        class HoldSound {
            std::vector<FMOD::ChannelGroup*> m_held;
        public:
            HoldSound() {
                auto audio = FMODAudioEngine::get();
                for (auto group : {audio->m_backgroundMusicChannel, audio->m_globalChannel}) {
                    bool paused = true;
                    if (!group || group->getPaused(&paused) != FMOD_OK || paused) continue;
                    if (group->setPaused(true) == FMOD_OK) m_held.push_back(group);
                }
                if (!m_held.empty() && audio->m_system) audio->m_system->update();
            }
            ~HoldSound() {
                if (m_held.empty()) return;
                for (auto group : m_held) group->setPaused(false);
                if (auto system = FMODAudioEngine::get()->m_system) system->update();
            }
            HoldSound(HoldSound const&) = delete;
            HoldSound& operator=(HoldSound const&) = delete;
        };

        // Opening or closing a level also changes the mouse cursor and keyboard.
        class InputGuard {
#ifdef GEODE_IS_WINDOWS
            CCEGLView* m_view = CCEGLView::get();
            bool m_shouldHide = m_view->m_bShouldHideCursor;
            bool m_hidden = m_view->m_bCursorHidden;
            bool m_locked = m_view->m_bCursorLocked;
            CCKeyboardDispatcher* m_keyboard = CCKeyboardDispatcher::get();
            bool m_blockRepeat = m_keyboard->getBlockRepeat();
            // Switches on GameManager that PlayLayer::init turns on
            std::array<std::pair<uint8_t*, uint8_t>, 4> m_flags = [] {
                auto base = reinterpret_cast<uint8_t*>(GameManager::get());
                std::array<std::pair<uint8_t*, uint8_t>, 4> flags;
                size_t i = 0;
                for (auto offset : {0x269, 0x3be, 0x421, 0x448}) flags[i++] = {base + offset, base[offset]};
                return flags;
            }();

        public:
            ~InputGuard() {
                m_view->m_bShouldHideCursor = m_shouldHide;
                if (m_view->m_bCursorLocked != m_locked) m_view->toggleLockCursor(m_locked);
                m_view->showCursor(!m_hidden);
                m_keyboard->setBlockRepeat(m_blockRepeat);
                for (auto [flag, value] : m_flags) *flag = value;
            }
#endif
        };

        constexpr double STEPS_PER_SECOND = 240.0; // same as normal play
        constexpr int MAX_STEPS = 8;               // per frame, so slow frames stay affordable
        constexpr int BUSY_STEPS = 4;              // when it's struggling. Still faster steps than the screen
        constexpr float BUSY_WORK = 11.f;          // ms a frame

        // Makes the engine work out a sprite's corners again on the next draw
        void refresh(CCSprite* sprite) {
            if (!sprite) return;
            sprite->setDirty(true);
            for (auto child : CCArrayExt<CCNode*>(sprite->getChildren())) {
                if (auto part = typeinfo_cast<CCSprite*>(child)) refresh(part);
            }
        }
    }

    namespace {
        // What's about to be drawn for a sprite isn't what the sprite itself worked out
        bool isLost(CCSprite* sprite) {
            if (!sprite || sprite->isDirty()) return false; // dirty ones are worked out anyway
            auto atlas = sprite->getTextureAtlas();
            if (!atlas) return false;
            auto index = sprite->getAtlasIndex();
            if (index >= atlas->getTotalQuads()) return true;
            auto const& mine = sprite->m_sQuad;
            auto const& drawn = atlas->getQuads()[index];
            auto same = [](ccVertex3F const& a, ccVertex3F const& b) { return a.x == b.x && a.y == b.y; };
            return same(mine.bl.vertices, mine.tr.vertices) || !same(mine.bl.vertices, drawn.bl.vertices)
                || !same(mine.tr.vertices, drawn.tr.vertices);
        }
    }

    bool TriggerPreview::insideCopy() { return s_depth > 0; }
    TriggerPreview* TriggerPreview::get() { return s_preview; }
    bool TriggerPreview::enabled() { return Mod::get()->getSavedValue<bool>("trigger-preview", false); }
    bool TriggerPreview::cameraEnabled() { return Mod::get()->getSavedValue<bool>("trigger-preview-camera", true); }

    TriggerPreview* TriggerPreview::create(LevelEditorLayer* editor) {
        auto ret = new TriggerPreview();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool TriggerPreview::init(LevelEditorLayer* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        this->setID("trigger-preview"_spr);
        s_preview = this;
        return true;
    }

    TriggerPreview::~TriggerPreview() {
        this->dropCopy();
        if (s_preview == this) s_preview = nullptr;
    }

    void TriggerPreview::onExit() {
        this->stop();
        this->dropCopy();
        CCNode::onExit();
    }

    void TriggerPreview::dropCopy() {
        m_running = false;
        this->listenToMusic(false);
        m_copyOf = {};
        if (!m_copy) return;
        log::info("Trigger preview: removing the copy");
        SessionLog::get().endRun(); // before its objects are gone
        InputGuard input;
        Sandbox sandbox(m_copy);
        this->wakeLayers(false);
        auto copy = m_copy;
        m_copy = nullptr;
        if (copy->m_shaderLayer) copy->m_shaderLayer->onExit();
        copy->cleanup(); // also stops everything its children were waiting to do
        copy->release();
    }

    bool TriggerPreview::needsLoading() {
        if (!m_copy) return true;
        LevelPrint now(std::string(m_editor->getLevelString()));
        if (now == m_copyOf) return false;
        SessionLog::get().event(fmt::format(
            "The level changed since the last copy: {} objects new or different, {} gone or different, settings {}",
            now.notIn(m_copyOf), m_copyOf.notIn(now), now.sameSettings(m_copyOf) ? "the same" : "changed"
        ));
        return true;
    }

    bool TriggerPreview::load() {
        if (m_failed) return false;
        this->dropCopy();

        HoldSound hold; // in case it's turned on while the music plays
        auto started = std::chrono::steady_clock::now();
        std::string text = m_editor->getLevelString();
        auto original = m_editor->m_level;
        // Written first, so the file shows where it got to if the game crashes here
        SessionLog::get().event(fmt::format(
            "Copying \"{}\" ({} objects)", std::string(original->m_levelName), m_editor->m_objects->count()
        ));

        auto level = GJGameLevel::create();
        level->m_levelName = original->m_levelName;
        // Play mode expects packed level text. 1 is the fastest packing
        level->m_levelString = ZipUtils::compressString(text, false, 1, 11);
        level->m_levelType = GJLevelType::Editor;
        level->m_audioTrack = original->m_audioTrack;
        level->m_songID = original->m_songID;
        level->m_songIDs = original->m_songIDs;
        level->m_sfxIDs = original->m_sfxIDs;
        level->m_levelLength = original->m_levelLength;
        level->m_twoPlayerMode = original->m_twoPlayerMode;
        level->m_gameVersion = original->m_gameVersion;

        {
            InputGuard input;
            Sandbox sandbox(nullptr);
            // Never added to the screen, so it can't react to keys or run by itself
            m_copy = PlayLayer::create(level, false);
            if (m_copy) {
                m_copy->retain();
                GameManager::get()->m_playLayer = m_copy;
                GameManager::get()->m_gameLayer = m_copy;
                // Screen effects fade using actions, and those need this to be active
                if (m_copy->m_shaderLayer) m_copy->m_shaderLayer->onEnter();
            }
        }

        if (!m_copy || !m_copy->m_objects || !m_copy->m_player1 || !m_copy->m_groundLayer || !m_copy->m_uiLayer) {
            log::error("Trigger preview: the copy didn't load completely");
            SessionLog::get().event("The copy didn't load completely, so the preview is off");
            m_failed = true;
            this->dropCopy();
            return false;
        }
        m_copyOf = LevelPrint(text);

        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        log::info("Trigger preview: copied {} objects in {} ms", m_copy->m_objects->count(), ms);
        SessionLog::get().event(fmt::format("Copied {} objects in {} ms", m_copy->m_objects->count(), ms));
        return true;
    }

    // Puts the copy at a moment in the level. Uses the game's own start position
    // code, so everything that triggered earlier is already in its place.
    bool TriggerPreview::seek(double time) {
        auto started = std::chrono::steady_clock::now();
        auto pos = m_editor->m_drawGridLayer->posForTime(static_cast<float>(time));
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) return false;

        HoldSound hold;
        Sandbox sandbox(m_copy);
        this->restoreCamera();

        Ref<StartPosObject> start = nullptr;
        if (time > .01) {
            auto made = GameObject::createWithKey(31);
            start = typeinfo_cast<StartPosObject*>(made);
            if (!start) return false;
            start->firstSetup();
            start->customSetup();
            start->setStartPos(CCPoint{pos.x, std::max(pos.y, 105.f)});
            start->m_startSettings->m_startSpeed = m_editor->m_levelSettings->m_startSpeed;
        }
        auto& session = SessionLog::get();
        session.endRun();
        session.catchingUp(true);
        m_copy->setActiveStartPosObject(start);
        m_copy->m_isTestMode = true; // never counts as a real attempt
        m_copy->resetLevel();
        m_copy->m_resumeTimer = 0;
        m_copy->m_started = true;
        m_time = time;
        m_startedAt = time;
        m_frames = m_steps = m_blockedFrames = m_revived = 0;

        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        log::info("Trigger preview: started at {:.2f} s (x {:.0f}) in {} ms", time, pos.x, ms);
        session.catchingUp(false);
        session.event(fmt::format(
            "Preview started at {:.2f} s (x {:.0f}), camera effects {}, ready in {} ms",
            time, pos.x, cameraEnabled() ? "on" : "off", ms
        ));
        session.beginRun();
        return true;
    }

    void TriggerPreview::start() {
        if (!m_copy || m_failed) return;
        m_running = this->seek(m_editor->m_drawGridLayer->m_playbackTime);
        if (!m_running) {
            log::warn("Trigger preview: couldn't start here");
            SessionLog::get().event("The preview couldn't start here");
            Notification::create("Trigger preview can't start at this spot", NotificationIcon::Warning)->show();
            return;
        }
        this->listenToMusic(true); // before the sandbox, which puts sound settings back
        Sandbox sandbox(m_copy);
        this->wakeLayers(true);
        m_copy->m_skipAudioStep = true; // pulse with the real sound, for built-in songs too
        m_copy->m_isSilent = false;
    }

    void TriggerPreview::stop() {
        if (!m_running) return;
        m_running = false;
        this->listenToMusic(false);
        this->afterEditorDraw();
        log::info(
            "Trigger preview: stopped. Played {:.2f} s in {} frames and {} steps, hid {} layers, {} frames blocked, {} objects switched back on",
            m_time - m_startedAt, m_frames, m_steps, m_hiddenCount, m_blockedFrames, m_revived
        );
        auto& session = SessionLog::get();
        session.event(fmt::format(
            "Preview stopped. Played {:.2f} s in {} frames and {} steps, {} frames blocked by another mod, {} objects switched back on",
            m_time - m_startedAt, m_frames, m_steps, m_blockedFrames, m_revived
        ));
        session.endRun();
        if (!m_copy) return;
        Sandbox sandbox(m_copy);
        this->wakeLayers(false);
    }

    // Monster animations and particles only play on layers the engine thinks are
    // on screen. The copy never is, so say so for just its object layers.
    void TriggerPreview::wakeLayers(bool awake) {
        if (!m_copy || m_layersAwake == awake) return;
        m_layersAwake = awake;
        for (CCNode* layer : {m_copy->m_objectParent, m_copy->m_inShaderParent, m_copy->m_aboveShaderParent}) {
            if (!layer || layer->isRunning() == awake) continue;
            // One of these can be inside another one
            if (awake) layer->onEnter();
            else layer->onExit();
        }
    }

    // Everything the game picked for this frame should really be drawn. Objects
    // that never move are only worked out once, so if that gets lost they stay
    // gone. Work them out again every frame instead, like moving ones.
    void TriggerPreview::showEverything() {
        int count = std::min(m_copy->m_activeObjectsCount, static_cast<int>(m_copy->m_activeObjects.size()));
        auto turn = [this](GameObject* object) {
            return m_frames <= 3 || (reinterpret_cast<uintptr_t>(object) / 64 + m_frames) % 8 == 0;
        };
        for (int i = 0; i < count; i++) {
            auto object = m_copy->m_activeObjects[i];
            if (!object || object->m_isGroupDisabled || object->m_isDisabled || object->m_isDisabled2 || object->m_isInvisible) continue;
            if (!object->m_isActivated || !object->getParent()) {
                // Take the glow off first, because switching on adds it again
                if (auto glow = object->m_glowSprite; glow && glow->getParent()) glow->removeFromParentAndCleanup(false);
                object->m_isActivated = false;
                object->activateObject();
                m_revived++;
            }
            else if (!object->isVisible()) {
                object->setVisible(true);
                m_revived++;
            }
            // Working out every sprite again on every frame is slow with thousands of objects. Ones that
            // aren't drawn where they should be are done right away, and the rest takes turns.
            if (turn(object) || isLost(object) || isLost(object->m_colorSprite) || isLost(object->m_glowSprite)) {
                refresh(object);
                refresh(object->m_colorSprite);
                refresh(object->m_glowSprite);
            }
        }
    }

    // Once per run, count what's on screen, split into objects with and without groups
    void TriggerPreview::logDrawn() {
        struct Tally { int total = 0, off = 0, noLayer = 0, hidden = 0, seeThrough = 0, lost = 0; } tally[2];
        int count = std::min(m_copy->m_activeObjectsCount, static_cast<int>(m_copy->m_activeObjects.size()));
        for (int i = 0; i < count; i++) {
            auto object = m_copy->m_activeObjects[i];
            if (!object) continue;
            auto& t = tally[object->m_groupCount > 0];
            t.total++;
            if (!object->m_isActivated) t.off++;
            else if (!object->getParent()) t.noLayer++;
            else if (!object->isVisible()) t.hidden++;
            else if (object->getOpacity() == 0) t.seeThrough++;
            else if (auto atlas = object->getTextureAtlas()) {
                auto index = object->getAtlasIndex();
                if (index >= atlas->getTotalQuads()) t.lost++;
                else {
                    auto mine = object->getQuad();
                    auto& drawn = atlas->getQuads()[index];
                    bool empty = mine.bl.vertices.x == mine.tr.vertices.x && mine.bl.vertices.y == mine.tr.vertices.y;
                    if ((empty && !object->isDirty()) || mine.bl.vertices.x != drawn.bl.vertices.x || mine.bl.vertices.y != drawn.bl.vertices.y) t.lost++;
                }
            }
        }
        for (int grouped = 0; grouped < 2; grouped++) {
            auto& t = tally[grouped];
            auto text = fmt::format(
                "{} groups: {} on screen, {} switched off, {} without a layer, {} hidden, {} see-through, {} lost",
                grouped ? "with" : "without", t.total, t.off, t.noLayer, t.hidden, t.seeThrough, t.lost
            );
            log::info("Trigger preview: {}", text);
            SessionLog::get().line("  Objects " + text);
        }
    }

    // Moves the copy forward by one small step. These are the same steps the game
    // takes to prepare a start position: every trigger runs, but there's no real
    // player and the normal update loop isn't used. Bot and menu mods take over
    // that loop, which would otherwise freeze the copy.
    void TriggerPreview::step(double delta, bool last, CCPoint cameraMoved) {
        auto dt = static_cast<float>(delta);
        auto& state = m_copy->m_gameState;
        auto effects = m_copy->m_effectManager;
        auto player = m_copy->m_player1;

        m_time += delta;
        state.m_totalTime += delta;
        state.m_levelTime += delta;

        // The game counts steps too. Area, Move, Rotate and Scale triggers compare
        // this with the step an object was last moved on, to know when to take the
        // previous offset away. Without it, offsets pile up and objects twitch.
        state.m_stepCommandIndex = state.m_commandIndex;
        state.m_commandIndex += 2;
        state.m_currentProgress += 2;
        state.m_positionHistoryClock += static_cast<unsigned int>(std::lround(delta * STEPS_PER_SECOND * 1000.0));

        // The invisible player follows the music line
        CCPoint before = player->getPosition();
        CCPoint now = m_copy->posForTime(static_cast<float>(m_time));
        if (!std::isfinite(now.x) || !std::isfinite(now.y)) now = before;
        now.y = std::max(now.y, 105.f);
        auto moved = now - before;
        player->m_lastPosition = before;
        player->setPosition(now);

        effects->updateEffects(dt);
        for (auto& [id, value] : effects->m_unkMap288) value = false;
        m_copy->m_spawnTuples.clear();
        effects->updateSpawnTriggers(dt);
        m_copy->m_spawnTuples.clear();

        effects->m_unk780 = moved.x;
        effects->m_unk784 = moved.y;
        effects->m_cameraMoveX = -cameraMoved.x;
        effects->m_cameraMoveY = -cameraMoved.y;

        effects->updateTimers(dt, 1.f);
        // Sprites only need to follow on the last step before drawing
        effects->prepareMoveActions(dt, !last);
        m_copy->processMoveActionsStep(dt, last);
        effects->postMoveActions();
        m_copy->updateCollisionBlocks();
        m_copy->checkSpawnObjects();
        state.m_currentChannel = state.m_rotateChannel;
        m_copy->checkSpawnObjects();
        this->rememberPositions();
        effects->postCollisionCheck();
        state.processStateTriggers();
        state.updateTweenActions(dt);
        m_steps++;
    }

    // Advanced Follow triggers with a delay look up where things were earlier
    void TriggerPreview::rememberPositions() {
        auto& state = m_copy->m_gameState;
        if (state.m_positionHistoryTime && state.m_positionHistoryTime + 1000 > state.m_positionHistoryClock) return;
        state.m_positionHistoryTime = state.m_positionHistoryClock;
        state.m_positionHistoryIndex++;
        for (auto& [id, length] : m_copy->m_savePositionValues) {
            int slot = 0;
            CCPoint position;
            GameObject* object = nullptr;
            if (id == -3) {
                slot = state.m_cameraHistorySlot;
                position = state.m_cameraPosition;
            }
            else {
                if (id == -1) object = m_copy->m_player1;
                else if (id == -2) object = m_copy->m_player2;
                else if (auto it = m_copy->m_savePositionObjects.find(id); it != m_copy->m_savePositionObjects.end()) object = it->second;
                if (!object) continue;
                slot = object->m_unk52C;
                position = object->m_lastPosition;
            }
            if (slot < 0 || length <= 0) continue;
            size_t index = static_cast<size_t>(state.m_positionHistoryIndex % length + slot) * 2;
            if (index + 1 >= state.m_positionHistory.size()) continue;
            state.m_positionHistory[index] = position.x;
            state.m_positionHistory[index + 1] = position.y;
        }
    }

    void TriggerPreview::advance() {
        if (!m_running) return;
        auto ui = m_editor->m_editorUI;
        // The music can stop in many ways, so check the editor itself every frame
        if (!ui || !ui->m_playbackActive) {
            this->stop();
            return;
        }

        // Follow the music line, so the preview can't drift away from the song
        double target = m_editor->m_drawGridLayer->m_playbackTime;
        double behind = target - m_time;
        if (behind < -.25 || behind > 2.0) {
            if (!this->seek(target)) this->stop();
            return;
        }

        auto started = std::chrono::steady_clock::now();
        Sandbox sandbox(m_copy);
        m_frames++;
        this->restoreCamera();
        m_copy->m_started = true;
        m_copy->m_resumeTimer = 0;

        float frame = 0.f;
        int steps = 0;
        if (behind > .0005) {
            frame = static_cast<float>(behind);
            steps = std::clamp(static_cast<int>(std::ceil(behind * STEPS_PER_SECOND)), 1, m_usualWork > BUSY_WORK ? BUSY_STEPS : MAX_STEPS);
            auto cameraMoved = m_copy->m_gameState.m_cameraStepDiff / static_cast<float>(steps);
            for (int i = 0; i < steps; i++) this->step(behind / steps, i == steps - 1, cameraMoved);
        }

        auto stepped = std::chrono::steady_clock::now();

        // Then update what you see, once per frame. This also runs when no time has
        // passed, so scrolling and zooming stay smooth.
        m_copy->updateCamera(frame);
        m_copy->updateGradientLayers();
        m_copy->updateShaderLayer(frame);

        // The game fills this in while showing objects. If it's still empty after,
        // another mod stopped it.
        m_copy->m_cameraWidth = -1.f;
        m_copy->updateVisibility(frame);
        if (m_copy->m_cameraWidth < 0.f) m_blockedFrames++;
        // Counted before the repair below, so the log shows what was wrong
        if (m_frames == 20) this->logDrawn();
        this->showEverything();
        m_copy->updateLevelColors();
        m_copy->updateTimerLabels();
        m_copy->m_skipArtReload = false; // the game clears this after every update

        auto ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count();
        auto stepMs = std::chrono::duration<float, std::milli>(stepped - started).count();
        m_usualWork = m_frames == 1 ? ms : m_usualWork * .9f + ms * .1f;
        SessionLog::get().frame(m_copy, m_time, behind, steps, ms, stepMs);
    }

    // Gives the copy its own camera back before the game's code looks at it
    void TriggerPreview::restoreCamera() {
        if (!m_copy || !m_viewApplied) return;
        m_viewApplied = false;
        auto& state = m_copy->m_gameState;
        // If a trigger changed one of these since, the new value is the right one
        if (state.m_cameraZoom == m_viewZoom) state.m_cameraZoom = m_zoom;
        if (state.m_cameraPosition.equals(m_viewPos)) state.m_cameraPosition = m_cameraPos;
        if (state.m_cameraAngle == m_viewAngle) state.m_cameraAngle = m_angle;
        state.m_cameraLastPosition = m_lastCameraPos;
    }

    void TriggerPreview::withOwnCamera(FunctionRef<void()> run) {
        if (!m_copy || !m_viewApplied) return run();
        auto& state = m_copy->m_gameState;
        auto zoom = state.m_cameraZoom;
        auto position = state.m_cameraPosition;
        auto last = state.m_cameraLastPosition;
        state.m_cameraZoom = m_zoom;
        state.m_cameraPosition = m_cameraPos;
        state.m_cameraLastPosition = m_lastCameraPos;
        run();
        state.m_cameraZoom = zoom;
        state.m_cameraPosition = position;
        state.m_cameraLastPosition = last;
    }

    // The game has just placed the copy's camera where a player would see it.
    // Show it from where you're looking in the editor instead.
    void TriggerPreview::applyCamera() {
        if (!m_copy) return;
        auto& state = m_copy->m_gameState;
        m_zoom = state.m_cameraZoom;
        m_cameraPos = state.m_cameraPosition;
        m_angle = state.m_cameraAngle;
        m_lastCameraPos = state.m_cameraLastPosition;

        auto win = CCDirector::get()->getWinSize();
        auto view = m_editor->m_objectLayer;
        float scale = view->getScale();
        auto center = view->convertToNodeSpace(win / 2.f);

        float zoom = scale;
        CCPoint extra {0.f, 0.f};
        if (cameraEnabled()) {
            zoom *= std::clamp(m_zoom, .1f, 10.f);
            extra = state.m_cameraOffset;
            if (state.m_cameraShakeEnabled) extra = extra + state.m_cameraShakeOffset;
        }
        else {
            state.m_cameraAngle = 0.f;
        }
        auto corner = center + extra - CCPoint{win.width, win.height} / (2.f * zoom);

        state.m_cameraZoom = zoom;
        state.m_cameraPosition = corner;
        state.m_cameraLastPosition = corner;
        m_viewApplied = true;
        m_viewZoom = zoom;
        m_viewPos = corner;
        m_viewAngle = state.m_cameraAngle;
        m_copy->m_objectLayer->setScale(zoom);
        m_copy->m_objectLayer->setPosition(corner * -zoom);
        m_copy->updateCameraBGArt(corner, zoom);
        m_copy->updateExtraGameLayers();
    }

    // Only skips drawing. Nothing about the objects themselves changes, and it's
    // undone straight after every frame.
    void TriggerPreview::hideReal() {
        for (CCNode* node : std::array<CCNode*, 4> {
            m_editor->m_background, m_editor->m_middleground, m_editor->m_groundLayer, m_editor->m_groundLayer2
        }) {
            if (!node || !node->isVisible()) continue;
            node->setVisible(false);
            m_hidden.push_back(node);
        }
        for (auto layer : {m_editor->m_objectLayer, m_editor->m_inShaderObjectLayer, m_editor->m_aboveShaderObjectLayer}) {
            if (!layer) continue;
            for (auto child : CCArrayExt<CCNode*>(layer->getChildren())) {
                if (!child->isVisible() || child == m_editor->m_drawGridLayer) continue;
                if (
                    typeinfo_cast<CCSpriteBatchNode*>(child) || typeinfo_cast<CCNodeContainer*>(child) ||
                    typeinfo_cast<CCParticleBatchNode*>(child) || typeinfo_cast<CCParticleSystem*>(child)
                ) {
                    child->setVisible(false);
                    m_hidden.push_back(child);
                }
            }
        }
    }

    void TriggerPreview::beforeEditorDraw() {
        this->advance();
        if (!m_running || !m_hidden.empty()) return;
        this->hideReal();
        m_hiddenCount = static_cast<int>(m_hidden.size());
    }

    void TriggerPreview::afterEditorDraw() {
        for (auto node : m_hidden) node->setVisible(true);
        m_hidden.clear();
    }

    namespace {
        // Hides things for one draw, and puts back exactly how they were
        class HideForNow {
            std::vector<CCNode*> m_nodes;
        public:
            void add(CCNode* node) {
                if (!node || !node->isVisible()) return;
                node->setVisible(false);
                m_nodes.push_back(node);
            }
            ~HideForNow() {
                for (auto node : m_nodes) node->setVisible(true);
            }
        };

        bool isInside(CCNode* node, CCNode* parent) {
            for (; node; node = node->getParent()) if (node == parent) return true;
            return false;
        }
    }

    void TriggerPreview::visit() {
        if (!m_running || !m_copy) return;
        Sandbox sandbox(m_copy);
        HideForNow hide;

        std::array<CCNode*, 4> scenery {m_copy->m_background, m_copy->m_middleground, m_copy->m_groundLayer, m_copy->m_groundLayer2};
        // With camera effects off, these are drawn behind the editor's grid instead
        if (!cameraEnabled()) for (auto node : scenery) hide.add(node);

        // Keep the level, drop the attempt text, progress bar, pause button and so on
        for (auto child : CCArrayExt<CCNode*>(m_copy->getChildren())) {
            bool keep = child == m_copy->m_objectParent || child == m_copy->m_inShaderParent
                || child == m_copy->m_aboveShaderParent || child == m_copy->m_shaderLayer
                || isInside(m_copy->m_uiTriggerUI, child);
            for (auto node : scenery) keep = keep || isInside(node, child);
            if (!keep) hide.add(child);
        }
        hide.add(m_copy->m_attemptLabel);

        // Objects that stick to the screen sit in between the game's own buttons
        if (isInside(m_copy->m_uiTriggerUI, m_copy->m_uiLayer)) {
            for (auto child : CCArrayExt<CCNode*>(m_copy->m_uiLayer->getChildren())) {
                if (!isInside(m_copy->m_uiTriggerUI, child)) hide.add(child);
            }
        }

        m_copy->togglePlayerVisibility(false);
        m_copy->visit();
    }

    void TriggerPreview::drawBackdrop() {
        if (!m_running || !m_copy || cameraEnabled()) return;
        Sandbox sandbox(m_copy);
        // visit() skips the ones the level has hidden
        for (CCNode* node : std::array<CCNode*, 4> {
            m_copy->m_background, m_copy->m_middleground, m_copy->m_groundLayer, m_copy->m_groundLayer2
        }) {
            if (node) node->visit();
        }
    }

    PreviewBackdrop* PreviewBackdrop::create() {
        auto ret = new PreviewBackdrop();
        if (ret->init()) {
            ret->autorelease();
            ret->setID("preview-backdrop"_spr);
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void PreviewBackdrop::visit() {
        if (auto preview = TriggerPreview::get()) preview->drawBackdrop();
    }

    // Objects that pulse follow how loud the song is. The game only measures that
    // while this is on, and the editor leaves it off.
    void TriggerPreview::listenToMusic(bool on) {
        if (m_listening == on) return;
        m_listening = on;
        auto audio = FMODAudioEngine::get();
        if (on) {
            m_meterBefore = audio->m_metering;
            audio->m_metering = true;
            audio->m_pulse1 = audio->m_pulse2 = audio->m_pulse3 = .1f; // what a level starts with
        }
        else {
            audio->m_metering = m_meterBefore;
        }
    }
}

using sylen::TriggerPreview;

// Everything below only applies to the copy. Normal levels and the editor go
// straight to the game's own code.

class $modify(PreviewBaseLayer, GJBaseGameLayer) {
    void visit() {
        auto preview = TriggerPreview::get();
        bool editor = preview && preview->isRunning() && !TriggerPreview::insideCopy()
            && static_cast<GJBaseGameLayer*>(this) == GameManager::get()->m_levelEditorLayer;
        if (editor) preview->beforeEditorDraw();
        GJBaseGameLayer::visit();
        if (editor) preview->afterEditorDraw();
    }

    void updateCamera(float dt) {
        auto preview = TriggerPreview::insideCopy() ? TriggerPreview::get() : nullptr;
        if (preview) preview->restoreCamera();
        GJBaseGameLayer::updateCamera(dt);
        if (preview) preview->applyCamera();
    }

    // Bot and menu mods replace this to control normal play. Leave the copy out of it.
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GJBaseGameLayer::getModifiedDelta", Priority::First);
        (void)self.setHookPriorityPre("GJBaseGameLayer::updateCameraBGArt", Priority::First);
    }
    double getModifiedDelta(float dt) {
        if (TriggerPreview::insideCopy()) return dt;
        return GJBaseGameLayer::getModifiedDelta(dt);
    }

    // Editor mods assume anything that isn't being played is the open editor, and
    // read it as one. The copy isn't, so say it's being played.
    void updateCameraBGArt(CCPoint position, float zoom) {
        if (!TriggerPreview::insideCopy()) return GJBaseGameLayer::updateCameraBGArt(position, zoom);
        auto before = m_playbackMode;
        m_playbackMode = PlaybackMode::Playing;
        GJBaseGameLayer::updateCameraBGArt(position, zoom);
        m_playbackMode = before;
    }

    // Area triggers can follow the camera. That means the player's camera, not
    // wherever you're looking in the editor.
    void processAreaEffects(std::vector<EnterEffectInstance>* effects, GJAreaActionType type, float dt, bool visibleFrame) {
        auto preview = TriggerPreview::insideCopy() ? TriggerPreview::get() : nullptr;
        if (!preview) return GJBaseGameLayer::processAreaEffects(effects, type, dt, visibleFrame);
        preview->withOwnCamera([&] { GJBaseGameLayer::processAreaEffects(effects, type, dt, visibleFrame); });
    }

    // Area triggers are by far the slowest part of a big level, and only the last small step before
    // drawing can be seen. In the steps before it, only their fading from one value to another goes on.
    void processAreaActions(float dt, bool visibleFrame) {
        if (!TriggerPreview::insideCopy() || visibleFrame) return GJBaseGameLayer::processAreaActions(dt, visibleFrame);
        for (auto effects : {
            &m_gameState.m_moveEffectInstances, &m_gameState.m_rotateEffectInstances, &m_gameState.m_scaleEffectInstances
        }) {
            for (auto& effect : *effects) if (!effect.m_paused) effect.updateTransitions(dt, this);
        }
    }

    // There's no real player, so nothing gets touched
    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        if (TriggerPreview::insideCopy()) return 0;
        return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
    }

    void triggerShaderCommand(ShaderGameObject* object) {
        if (TriggerPreview::insideCopy() && !TriggerPreview::cameraEnabled()) return;
        GJBaseGameLayer::triggerShaderCommand(object);
    }

    // This changes the speed of the whole game, not just of this level
    void applyTimeWarp(float timeWarp) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::applyTimeWarp(timeWarp);
    }

    // The editor already plays the song and sound effects
    void activateSongTrigger(SongTriggerGameObject* object) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::activateSongTrigger(object);
    }
    void activateSongEditTrigger(SongTriggerGameObject* object) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::activateSongEditTrigger(object);
    }
    void activateSFXTrigger(SFXTriggerGameObject* object) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::activateSFXTrigger(object);
    }
    void activateSFXEditTrigger(SFXTriggerGameObject* object) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::activateSFXEditTrigger(object);
    }
    void processActivatedAudioTriggers(float time) {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::processActivatedAudioTriggers(time);
    }
    void processQueuedAudioTriggers() {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::processQueuedAudioTriggers();
    }
    void updateProximityVolumeEffects() {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::updateProximityVolumeEffects();
    }
    void updateAudioVisualizer() {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::updateAudioVisualizer();
    }
    void pauseAudio() {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::pauseAudio();
    }
    void resumeAudio() {
        if (!TriggerPreview::insideCopy()) GJBaseGameLayer::resumeAudio();
    }
};

class $modify(PreviewPlayLayer, PlayLayer) {
    void startMusic() {
        if (!TriggerPreview::insideCopy()) PlayLayer::startMusic();
    }
    void prepareMusic(bool dontWait) {
        if (!TriggerPreview::insideCopy()) PlayLayer::prepareMusic(dontWait);
    }
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (!TriggerPreview::insideCopy()) PlayLayer::destroyPlayer(player, object);
    }
    void checkForEnd() {
        if (!TriggerPreview::insideCopy()) PlayLayer::checkForEnd();
    }
    void activatePlatformerEndTrigger(EndTriggerGameObject* object, std::vector<int> const& remapKeys) {
        if (!TriggerPreview::insideCopy()) PlayLayer::activatePlatformerEndTrigger(object, remapKeys);
    }
    void playEndAnimationToPos(CCPoint position) {
        if (!TriggerPreview::insideCopy()) PlayLayer::playEndAnimationToPos(position);
    }
    void levelComplete() {
        if (!TriggerPreview::insideCopy()) PlayLayer::levelComplete();
    }
    void updateAttempts() {
        if (!TriggerPreview::insideCopy()) PlayLayer::updateAttempts();
    }
    void onQuit() {
        if (!TriggerPreview::insideCopy()) PlayLayer::onQuit();
    }
    void pauseGame(bool unfocused) {
        if (!TriggerPreview::insideCopy()) PlayLayer::pauseGame(unfocused);
    }
};

// Editor mods change how some objects look as they're made, and expect the editor
// to be open. It is, so let them find it while the copy's objects are made.
class $modify(PreviewObjects, GameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriorityPre("GameObject::objectFromVector", Priority::First);
    }
    static GameObject* objectFromVector(
        std::vector<std::string>& values, std::vector<void*>& exists, GJBaseGameLayer* layer, bool lowDetail
    ) {
        auto preview = TriggerPreview::insideCopy() ? TriggerPreview::get() : nullptr;
        if (!preview) return GameObject::objectFromVector(values, exists, layer, lowDetail);
        auto gm = GameManager::get();
        auto before = gm->m_levelEditorLayer;
        gm->m_levelEditorLayer = preview->editor();
        auto object = GameObject::objectFromVector(values, exists, layer, lowDetail);
        gm->m_levelEditorLayer = before;
        return object;
    }
};

// The flash when a player appears
class $modify(PreviewPlayer, PlayerObject) {
    void playSpawnEffect() {
        if (!TriggerPreview::insideCopy()) PlayerObject::playSpawnEffect();
    }
};

class $modify(PreviewStats, GameStatsManager) {
    void incrementStat(char const* key, int amount) {
        if (!TriggerPreview::insideCopy()) GameStatsManager::incrementStat(key, amount);
    }
};

class $modify(PreviewAudio, FMODAudioEngine) {
    void loadMusic(std::string path, float speed, float unknown, float volume, bool shouldLoop, int musicID, int channelID, bool dontReset) {
        if (!TriggerPreview::insideCopy()) {
            FMODAudioEngine::loadMusic(path, speed, unknown, volume, shouldLoop, musicID, channelID, dontReset);
        }
    }
    void stopAllEffects() {
        if (!TriggerPreview::insideCopy()) FMODAudioEngine::stopAllEffects();
    }
    void stopAllMusic(bool clear) {
        if (!TriggerPreview::insideCopy()) FMODAudioEngine::stopAllMusic(clear);
    }
    // Resetting a level turns reverb off, and can pause or stop single sounds. Those
    // belong to the editor, so the copy never gets to them.
    void updateReverb(FMODReverbPreset preset, bool force) {
        if (!TriggerPreview::insideCopy()) FMODAudioEngine::updateReverb(preset, force);
    }
    FMOD::Channel* channelForChannelID(int id) {
        if (TriggerPreview::insideCopy()) return nullptr;
        return FMODAudioEngine::channelForChannelID(id);
    }
    void stopChannel(FMOD::Channel* channel, bool loop, float delay) {
        if (!TriggerPreview::insideCopy()) FMODAudioEngine::stopChannel(channel, loop, delay);
    }
    int playEffect(std::string path, float speed, float unknown, float volume) {
        if (TriggerPreview::insideCopy()) return 0;
        return FMODAudioEngine::playEffect(path, speed, unknown, volume);
    }
};
