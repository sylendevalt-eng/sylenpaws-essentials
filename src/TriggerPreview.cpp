#include "TriggerPreview.hpp"

#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GameStatsManager.hpp>
#include <Geode/modify/PlayLayer.hpp>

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
                s_depth--;
            }
            Sandbox(Sandbox const&) = delete;
            Sandbox& operator=(Sandbox const&) = delete;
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

        constexpr double MAX_STEP = 1.0 / 30.0;
        constexpr int MAX_STEPS = 6;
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
        // After the editor has moved the music line
        this->scheduleUpdateWithPriority(10);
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
        m_copyOf.clear();
        if (!m_copy) return;
        log::info("Trigger preview: removing the copy");
        InputGuard input;
        Sandbox sandbox(m_copy);
        auto copy = m_copy;
        m_copy = nullptr;
        if (copy->m_shaderLayer) copy->m_shaderLayer->onExit();
        copy->cleanup(); // also stops everything its children were waiting to do
        copy->release();
    }

    bool TriggerPreview::needsLoading() {
        return !m_copy || std::string(m_editor->getLevelString()) != m_copyOf;
    }

    bool TriggerPreview::load() {
        if (m_failed) return false;
        this->dropCopy();

        auto started = std::chrono::steady_clock::now();
        std::string text = m_editor->getLevelString();
        auto original = m_editor->m_level;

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
            m_failed = true;
            this->dropCopy();
            return false;
        }
        m_copyOf = std::move(text);

        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        log::info("Trigger preview: copied {} objects in {} ms", m_copy->m_objects->count(), ms);
        return true;
    }

    // Puts the copy at a moment in the level. Uses the game's own start position
    // code, so everything that triggered earlier is already in its place.
    bool TriggerPreview::seek(double time) {
        auto started = std::chrono::steady_clock::now();
        auto pos = m_editor->m_drawGridLayer->posForTime(static_cast<float>(time));
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) return false;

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
        m_copy->setActiveStartPosObject(start);
        m_copy->m_isTestMode = true; // never counts as a real attempt
        m_copy->resetLevel();
        m_copy->m_resumeTimer = 0;
        m_copy->m_started = true;
        m_time = time;

        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        log::info("Trigger preview: started at {:.2f} s (x {:.0f}) in {} ms", time, pos.x, ms);
        return true;
    }

    void TriggerPreview::start() {
        if (!m_copy || m_failed) return;
        m_running = this->seek(m_editor->m_drawGridLayer->m_playbackTime);
        if (!m_running) log::warn("Trigger preview: couldn't start here");
    }

    void TriggerPreview::stop() {
        if (!m_running) return;
        m_running = false;
        this->afterEditorDraw();
        log::info("Trigger preview: stopped");
    }

    void TriggerPreview::update(float) {
        if (!m_running) return;
        auto ui = m_editor->m_editorUI;
        // The music can stop in many ways, so check the editor itself every frame
        if (!ui || !ui->m_playbackActive || m_editor->m_playbackMode != PlaybackMode::Not) {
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

        Sandbox sandbox(m_copy);
        for (int i = 0; i < MAX_STEPS && behind > .0005; i++) {
            double step = std::min(behind, MAX_STEP);
            auto pos = m_editor->m_drawGridLayer->posForTime(static_cast<float>(m_time));
            if (std::isfinite(pos.x)) {
                // Put the invisible player on the music line
                CCPoint at {pos.x, std::max(pos.y, 105.f)};
                m_copy->m_player1->setPosition(at);
                m_copy->m_player1->m_yVelocity = 0.0;
                m_copy->m_player1->m_isDead = false;
            }
            this->restoreCamera();
            m_copy->m_resumeTimer = 0;
            m_copy->m_started = true;

            m_copy->update(static_cast<float>(step));
            m_time += step;
            behind -= step;
        }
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
    }

    // The game has just placed the copy's camera where a player would see it.
    // Show it from where you're looking in the editor instead.
    void TriggerPreview::applyCamera() {
        if (!m_copy) return;
        auto& state = m_copy->m_gameState;
        m_zoom = state.m_cameraZoom;
        m_cameraPos = state.m_cameraPosition;
        m_angle = state.m_cameraAngle;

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
        if (m_running && m_hidden.empty()) this->hideReal();
    }

    void TriggerPreview::afterEditorDraw() {
        for (auto node : m_hidden) node->setVisible(true);
        m_hidden.clear();
    }

    void TriggerPreview::visit() {
        if (!m_running || !m_copy) return;
        Sandbox sandbox(m_copy);
        bool camera = cameraEnabled();

        // Keep the level, drop the attempt text, progress bar, pause button and so on
        for (auto child : CCArrayExt<CCNode*>(m_copy->getChildren())) {
            bool keep = child == m_copy->m_objectParent || child == m_copy->m_inShaderParent
                || child == m_copy->m_aboveShaderParent || child == m_copy->m_shaderLayer;
            if (!keep) child->setVisible(false);
        }
        m_copy->m_uiLayer->setVisible(false);
        if (m_copy->m_attemptLabel) m_copy->m_attemptLabel->setVisible(false);

        // With camera effects off, the editor's own background and grid stay visible
        if (m_copy->m_background) m_copy->m_background->setVisible(camera);
        for (CCNode* node : {
            static_cast<CCNode*>(m_copy->m_groundLayer), static_cast<CCNode*>(m_copy->m_groundLayer2),
            static_cast<CCNode*>(m_copy->m_middleground)
        }) {
            if (node) node->setVisible(false);
        }

        m_copy->togglePlayerVisibility(false);
        m_copy->visit();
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

    // There's no real player, so nothing gets touched
    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        if (TriggerPreview::insideCopy()) return 0;
        return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
    }

    void triggerShaderCommand(ShaderGameObject* object) {
        if (TriggerPreview::insideCopy() && !TriggerPreview::cameraEnabled()) return;
        GJBaseGameLayer::triggerShaderCommand(object);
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
    int playEffect(std::string path, float speed, float unknown, float volume) {
        if (TriggerPreview::insideCopy()) return 0;
        return FMODAudioEngine::playEffect(path, speed, unknown, volume);
    }
};
