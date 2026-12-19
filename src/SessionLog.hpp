#pragma once

#include <Geode/Geode.hpp>

namespace sylen {
    // A plain text file about every preview in one run of the game, written so it
    // can be sent along when something looks wrong.
    class SessionLog {
    public:
        static SessionLog& get();

        // Heading with the time of day in front
        void event(std::string const& text);
        void line(std::string const& text);

        // One preview, from starting the music to stopping it
        void beginRun();
        void endRun();
        void catchingUp(bool value) { m_catchingUp = value; }

        void trigger(EffectGameObject* object, int step, double time, int uniqueID);
        void frame(PlayLayer* copy, double time, double behind, int steps, float workMs, float stepMs);

    private:
        struct Watched {
            cocos2d::CCPoint position;
            cocos2d::CCPoint moved;
            float rotation = 0.f;
            int flips = 0;
            float biggest = 0.f;
            int lastFrame = 0;
        };

        void open();
        void second(PlayLayer* copy, double time);

        std::ofstream m_file;
        bool m_failed = false;
        bool m_catchingUp = false;
        bool m_running = false;

        int m_frame = 0;
        int m_written = 0;
        int m_skipped = 0;
        std::map<std::string, int> m_triggerCounts;
        std::map<std::string, int> m_earlier;
        std::pair<void*, int> m_lastTrigger {nullptr, -1};
        std::unordered_map<GameObject*, Watched> m_watched;

        // Gathered over the current second
        std::chrono::steady_clock::time_point m_secondStart;
        int m_secondFrames = 0;
        int m_secondSteps = 0;
        float m_secondWork = 0.f;
        float m_worstWork = 0.f;
        float m_secondStepWork = 0.f;
        double m_worstBehind = 0.0;
        float m_quietest = 10.f;
        float m_loudest = 0.f;
        int m_pulsing = 0;
    };

    std::string triggerName(int id);
}
