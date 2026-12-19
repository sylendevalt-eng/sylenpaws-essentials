#pragma once

#include "Song.hpp"

namespace sylen {
    // A ruler with the song's bars and beats along the bottom of the level, drawn over the editor
    class BeatRuler : public cocos2d::CCNode {
    protected:
        EditorUI* m_editor = nullptr;
        cocos2d::CCDrawNode* m_draw = nullptr;
        std::vector<cocos2d::CCLabelBMFont*> m_labels;
        Tempo m_tempo;
        std::vector<Beat> m_beats;

        // What the last drawing was based on
        cocos2d::CCPoint m_drawnAt;
        float m_drawnScale = 0.f;
        float m_drawnBottom = 0.f;
        bool m_stale = true;
        float m_wait = 0.f;

        bool init(EditorUI* editor);
        void findBeats();
        void redraw();

    public:
        static BeatRuler* create(EditorUI* editor);
        static BeatRuler* get();
        ~BeatRuler() override;

        static bool shown();
        static bool linesShown();
        void refresh(); // after the tempo or a switch changed
        void redrawSoon() { m_stale = true; }
        void update(float dt) override;
    };
}
