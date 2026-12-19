#pragma once

#include "BeatMath.hpp"
#include "Tempo.hpp"

#include <Geode/Geode.hpp>
#include <Geode/fmod/fmod.hpp>

namespace sylen {
    // The BPM belongs to the song, so every level with the same song shares it
    namespace tempos {
        std::string fileOf(GJGameLevel* level); // the full path, also for replaced songs
        Tempo load(GJGameLevel* level);
        void save(GJGameLevel* level, Tempo const& tempo);
    }

    // Reads a whole song file and looks for beats. Slow, so call it from another thread.
    geode::Result<tempo::Onsets> readSong(FMOD::System* system, std::string const& path, std::atomic_bool const& cancel);

    // Plays the song with a click on every beat, apart from the editor's own music
    class SongPlayer {
        FMOD::Sound* m_song = nullptr;
        FMOD::Sound* m_click = nullptr;
        FMOD::Sound* m_barClick = nullptr;
        FMOD::Channel* m_channel = nullptr;
        std::vector<FMOD::Channel*> m_clicks;
        unsigned long long m_start = 0;
        double m_from = 0.0;
        double m_clickedUntil = 0.0;
        int m_rate = 48000;
        double m_delay = 0.0;

        FMOD::Sound* makeClick(float pitch);
        double mixed() const; // how far the sound card has been given sound
        void dropClicks();

    public:
        SongPlayer() = default;
        SongPlayer(SongPlayer const&) = delete;
        ~SongPlayer();

        bool play(std::string const& path, double from);
        void stop();
        bool isPlaying() const;
        double time() const; // what you're hearing right now
        void update(Tempo const& tempo, bool clicks);
        void tempoChanged(); // takes back clicks that were planned for the old tempo
    };
}
