#pragma once

#include "Song.hpp"
#include "Ui.hpp"

namespace sylen {
    // Where you set the song's BPM: type it, detect it or tap along
    class TempoPopup : public ui::Window {
    protected:
        struct Reading {
            std::atomic_bool cancel = false;
        };

        EditorUI* m_editor = nullptr;
        Tempo m_tempo;
        std::string m_path;
        SongPlayer m_player;

        std::shared_ptr<Reading> m_reading;
        std::shared_ptr<tempo::Onsets const> m_onsets; // empty until the song has been read
        bool m_busy = false;        // looking for the tempo
        bool m_detectWhenRead = false;

        float m_from = 0.f; // the left edge of the part that's shown, in seconds
        std::vector<double> m_taps;
        bool m_wasPlaying = false;

        geode::TextInput* m_bpmInput = nullptr;
        geode::TextInput* m_firstInput = nullptr;
        cocos2d::CCDrawNode* m_wave = nullptr;
        cocos2d::CCDrawNode* m_lines = nullptr;
        cocos2d::CCDrawNode* m_head = nullptr;
        cocos2d::CCNode* m_numbers = nullptr;
        cocos2d::CCNode* m_controls = nullptr;
        cocos2d::CCLabelBMFont* m_status = nullptr;
        cocos2d::CCLabelBMFont* m_empty = nullptr;

        bool init(EditorUI* editor);
        ~TempoPopup() override;

        void readInBackground();
        void detect();
        void found(tempo::Result result);
        void tap();
        void finishTaps();
        void togglePlay();
        void clickWave();
        void scroll(float seconds);

        void changed(bool inputs = true); // saves and shows the new tempo
        void showInputs();
        void say(std::string const& text, cocos2d::ccColor3B color = ui::WHITE);
        void redrawWave();
        void redrawLines();
        void rebuildControls();
        void update(float dt) override;
        void onClose(cocos2d::CCObject* sender) override;

    public:
        static TempoPopup* create(EditorUI* editor);
    };
}
