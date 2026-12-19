#include "Song.hpp"

#include <algorithm>
#include <cstring>

using namespace geode::prelude;

namespace sylen {
    namespace tempos {
        std::string fileOf(GJGameLevel* level) {
            std::string path = level->getAudioFileName();
            return std::string(CCFileUtils::get()->fullPathForFilename(path.c_str(), false));
        }

        static std::string keyOf(GJGameLevel* level) {
            auto path = fileOf(level);
            auto cut = path.find_last_of("/\\");
            return cut == std::string::npos ? path : path.substr(cut + 1);
        }

        static Tempo read(matjson::Value const& json) {
            Tempo tempo;
            tempo.bpm = static_cast<float>(json["bpm"].asDouble().unwrapOr(0.0));
            tempo.firstBeat = static_cast<float>(json["first"].asDouble().unwrapOr(0.0));
            tempo.perBar = std::clamp(static_cast<int>(json["bar"].asInt().unwrapOr(4)), 1, 16);
            return tempo;
        }

        Tempo load(GJGameLevel* level) {
            auto songs = Mod::get()->getSavedValue<matjson::Value>("song-tempos", matjson::Value::object());
            if (auto mine = songs.get(keyOf(level))) return read(mine.unwrap());
            // Older versions remembered it by the level's name
            auto levels = Mod::get()->getSavedValue<matjson::Value>("timing", matjson::Value::object());
            if (auto mine = levels.get(std::string(level->m_levelName))) return read(mine.unwrap());
            return {};
        }

        void save(GJGameLevel* level, Tempo const& tempo) {
            auto songs = Mod::get()->getSavedValue<matjson::Value>("song-tempos", matjson::Value::object());
            auto mine = matjson::Value::object();
            mine["bpm"] = tempo.bpm;
            mine["first"] = tempo.firstBeat;
            mine["bar"] = tempo.perBar;
            songs[keyOf(level)] = mine;
            Mod::get()->setSavedValue("song-tempos", songs);
        }
    }

    Result<tempo::Onsets> readSong(FMOD::System* system, std::string const& path, std::atomic_bool const& cancel) {
        FMOD::Sound* sound = nullptr;
        if (system->createSound(path.c_str(), FMOD_OPENONLY | FMOD_IGNORETAGS, nullptr, &sound) != FMOD_OK || !sound) {
            return Err("Couldn't open the song");
        }
        struct Close {
            FMOD::Sound* sound;
            ~Close() { sound->release(); }
        } close {sound};

        FMOD_SOUND_FORMAT format = FMOD_SOUND_FORMAT_NONE;
        int channels = 0, bits = 0;
        float rate = 0.f;
        sound->getFormat(nullptr, &format, &channels, &bits);
        sound->getDefaults(&rate, nullptr);
        bool known = format == FMOD_SOUND_FORMAT_PCM8 || format == FMOD_SOUND_FORMAT_PCM16
            || format == FMOD_SOUND_FORMAT_PCM24 || format == FMOD_SOUND_FORMAT_PCM32 || format == FMOD_SOUND_FORMAT_PCMFLOAT;
        if (!known || channels < 1 || bits < 8 || rate < 4000.f) return Err("This kind of song file isn't supported");

        tempo::Listener listener(rate);
        size_t size = bits / 8, frame = size * channels;
        std::vector<char> raw(frame * 8192);
        std::vector<float> mono;
        // Half an hour is plenty, and stops anything strange from going on forever
        for (double left = rate * 1800.0; left > 0.0 && !cancel;) {
            unsigned int got = 0;
            auto result = sound->readData(raw.data(), static_cast<unsigned int>(raw.size()), &got);
            size_t frames = got / frame;
            mono.assign(frames, 0.f);
            for (size_t i = 0; i < frames * channels; i++) {
                char const* at = &raw[i * size];
                float value = 0.f;
                switch (format) {
                    case FMOD_SOUND_FORMAT_PCM8: value = static_cast<signed char>(*at) / 128.f; break;
                    case FMOD_SOUND_FORMAT_PCM16: { int16_t v; std::memcpy(&v, at, 2); value = v / 32768.f; break; }
                    case FMOD_SOUND_FORMAT_PCM24: {
                        auto u = reinterpret_cast<unsigned char const*>(at);
                        int32_t v = static_cast<int32_t>((uint32_t(u[0]) << 8) | (uint32_t(u[1]) << 16) | (uint32_t(u[2]) << 24));
                        value = v / 2147483648.f;
                        break;
                    }
                    case FMOD_SOUND_FORMAT_PCM32: { int32_t v; std::memcpy(&v, at, 4); value = v / 2147483648.f; break; }
                    default: std::memcpy(&value, at, 4); break;
                }
                mono[i / channels] += value / channels;
            }
            if (frames) listener.hear(mono.data(), frames);
            if (result != FMOD_OK || !frames) break;
            left -= static_cast<double>(frames);
        }
        auto onsets = listener.finish();
        if (onsets.all.empty()) return Err("Couldn't read the song");
        return Ok(std::move(onsets));
    }

    SongPlayer::~SongPlayer() {
        this->stop();
        if (m_click) m_click->release();
        if (m_barClick) m_barClick->release();
    }

    FMOD::Sound* SongPlayer::makeClick(float pitch) {
        constexpr int RATE = 44100, LENGTH = RATE * 3 / 100;
        std::vector<int16_t> samples(LENGTH);
        for (int i = 0; i < LENGTH; i++) {
            float t = static_cast<float>(i) / RATE;
            samples[i] = static_cast<int16_t>(std::sin(6.2831853f * pitch * t) * std::exp(-t * 140.f) * 26000.f);
        }
        FMOD_CREATESOUNDEXINFO info {};
        info.cbsize = sizeof(info);
        info.length = LENGTH * 2;
        info.numchannels = 1;
        info.defaultfrequency = RATE;
        info.format = FMOD_SOUND_FORMAT_PCM16;
        FMOD::Sound* sound = nullptr;
        // FMOD makes its own copy of the samples
        FMODAudioEngine::get()->m_system->createSound(
            reinterpret_cast<char const*>(samples.data()), FMOD_OPENMEMORY | FMOD_OPENRAW | FMOD_CREATESAMPLE | FMOD_LOOP_OFF,
            &info, &sound
        );
        return sound;
    }

    bool SongPlayer::play(std::string const& path, double from) {
        this->stop();
        auto engine = FMODAudioEngine::get();
        auto system = engine->m_system;
        if (!m_click) m_click = this->makeClick(1500.f);
        if (!m_barClick) m_barClick = this->makeClick(2300.f);

        auto mode = FMOD_LOOP_OFF | FMOD_2D | FMOD_ACCURATETIME | FMOD_IGNORETAGS;
        if (system->createStream(path.c_str(), mode, nullptr, &m_song) != FMOD_OK || !m_song) {
            m_song = nullptr;
            return false;
        }
        if (system->playSound(m_song, nullptr, true, &m_channel) != FMOD_OK || !m_channel) {
            this->stop();
            return false;
        }
        m_channel->setPosition(static_cast<unsigned int>(from * 1000.0), FMOD_TIMEUNIT_MS);
        m_channel->setVolume(engine->m_musicVolume > .05f ? engine->m_musicVolume : .5f);

        unsigned int block = 1024;
        int blocks = 4;
        system->getDSPBufferSize(&block, &blocks);
        system->getSoftwareFormat(&m_rate, nullptr, nullptr);
        m_rate = std::max(m_rate, 8000);
        m_delay = block * std::max(0.5, blocks - 1.5) / m_rate;

        unsigned long long now = 0;
        m_channel->getDSPClock(nullptr, &now);
        // A fixed start, so the clicks can be placed to the exact sample
        m_start = now + m_rate / 10;
        m_channel->setDelay(m_start, 0, false);
        m_from = from;
        m_clickedUntil = from - .001;
        m_channel->setPaused(false);
        return true;
    }

    void SongPlayer::dropClicks() {
        for (auto click : m_clicks) click->stop();
        m_clicks.clear();
    }

    void SongPlayer::stop() {
        this->dropClicks();
        if (m_channel) m_channel->stop();
        m_channel = nullptr;
        if (m_song) m_song->release();
        m_song = nullptr;
    }

    bool SongPlayer::isPlaying() const {
        bool playing = false;
        return m_channel && m_channel->isPlaying(&playing) == FMOD_OK && playing;
    }

    double SongPlayer::mixed() const {
        unsigned long long now = 0;
        if (!m_channel || m_channel->getDSPClock(nullptr, &now) != FMOD_OK || now < m_start) return m_from;
        return m_from + static_cast<double>(now - m_start) / m_rate;
    }

    double SongPlayer::time() const {
        return std::max(m_from, this->mixed() - m_delay);
    }

    void SongPlayer::tempoChanged() {
        this->dropClicks();
        m_clickedUntil = this->mixed();
    }

    void SongPlayer::update(Tempo const& tempo, bool clicks) {
        if (!this->isPlaying()) return;
        // Channels that are done can't be asked anything anymore
        std::erase_if(m_clicks, [](FMOD::Channel* click) {
            bool playing = false;
            return click->isPlaying(&playing) != FMOD_OK || !playing;
        });
        double until = this->mixed() + .25;
        if (!clicks || !tempo.isSet()) {
            if (!m_clicks.empty()) this->dropClicks();
            m_clickedUntil = this->mixed();
            return;
        }
        double length = tempo.length();
        long long beat = static_cast<long long>(std::floor((m_clickedUntil - tempo.firstBeat) / length)) + 1;
        for (double at; (at = tempo.firstBeat + beat * length) <= until; beat++) {
            if (at <= m_clickedUntil + .001) continue;
            m_clickedUntil = at;
            // Beats before the first one count backwards
            bool start = ((beat % tempo.perBar) + tempo.perBar) % tempo.perBar == 0;
            FMOD::Channel* click = nullptr;
            if (FMODAudioEngine::get()->m_system->playSound(start ? m_barClick : m_click, nullptr, true, &click) != FMOD_OK || !click) continue;
            click->setVolume(.6f);
            click->setDelay(m_start + static_cast<unsigned long long>(std::max(0.0, (at - m_from) * m_rate)), 0, false);
            click->setPaused(false);
            m_clicks.push_back(click);
        }
    }
}
