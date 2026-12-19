#pragma once

#include "LevelPrint.hpp"

#include <Geode/Geode.hpp>

namespace sylen {
    // Draws the copy's background, ground and middleground behind the editor's grid
    class PreviewBackdrop : public cocos2d::CCNode {
    public:
        static PreviewBackdrop* create();
        void visit() override;
    };

    // Plays the level's triggers on a hidden copy while the editor plays music.
    // The real objects are never moved, coloured or edited. While the preview is
    // on screen they are only skipped when drawing.
    class TriggerPreview : public cocos2d::CCNode {
    protected:
        LevelEditorLayer* m_editor = nullptr;
        PlayLayer* m_copy = nullptr;
        LevelPrint m_copyOf;        // the level the copy was made from
        bool m_running = false;
        bool m_failed = false;      // something went wrong, so stay off until reopened
        double m_time = 0.0;        // how far the copy has played, in level seconds

        // For the log, to see what went wrong if it doesn't play
        double m_startedAt = 0.0;
        int m_frames = 0;
        int m_steps = 0;
        int m_hiddenCount = 0;
        int m_blockedFrames = 0;
        int m_revived = 0;
        float m_usualWork = 0.f; // ms a frame, smoothed
        bool m_layersAwake = false;
        bool m_listening = false;
        bool m_meterBefore = false;

        // The copy's own camera, kept apart from the one we draw with
        float m_zoom = 1.f;
        cocos2d::CCPoint m_cameraPos;
        float m_angle = 0.f;

        cocos2d::CCPoint m_lastCameraPos;

        // The camera we draw with instead: where you're looking in the editor
        bool m_viewApplied = false;
        float m_viewZoom = 1.f;
        cocos2d::CCPoint m_viewPos;
        float m_viewAngle = 0.f;

        bool init(LevelEditorLayer* editor);
        bool seek(double time);
        void hideReal();
        void step(double delta, bool last, cocos2d::CCPoint cameraMoved);
        void rememberPositions();
        void showEverything();
        void logDrawn();
        void wakeLayers(bool awake);
        void listenToMusic(bool on);
        void advance();

        std::vector<cocos2d::CCNode*> m_hidden;

    public:
        static TriggerPreview* create(LevelEditorLayer* editor);
        static TriggerPreview* get();
        ~TriggerPreview() override;

        static bool enabled();
        static bool cameraEnabled();
        static bool insideCopy(); // true while the copy's code is running

        bool needsLoading();
        bool load();
        void start();
        void stop();
        void dropCopy();
        bool isRunning() const { return m_running; }
        bool hasFailed() const { return m_failed; }
        void tryAgain() { m_failed = false; }
        LevelEditorLayer* editor() const { return m_editor; }

        void restoreCamera();
        // Runs something while the game sees the copy's own camera
        void withOwnCamera(geode::FunctionRef<void()> run);
        void applyCamera(); // called after the game has worked out the copy's camera
        void beforeEditorDraw();
        void afterEditorDraw();
        void drawBackdrop();

        void visit() override;
        void onExit() override;
    };
}
