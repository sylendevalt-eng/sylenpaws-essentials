#include "TempoPopup.hpp"
#include "BeatRuler.hpp"

#include <thread>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        constexpr float W = 400.f, H = 240.f, EDGE = 14.f;
        constexpr float WAVE_Y = 84.f, WAVE_H = 62.f, WAVE_W = W - EDGE * 2;
        constexpr float SHOWN = 6.f; // seconds of the song at once

        float waveX(double time, float from) {
            return EDGE + static_cast<float>(time - from) / SHOWN * WAVE_W;
        }
    }

    TempoPopup* TempoPopup::create(EditorUI* editor) {
        auto ret = new TempoPopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    TempoPopup::~TempoPopup() {
        if (m_reading) m_reading->cancel = true;
    }

    bool TempoPopup::init(EditorUI* editor) {
        if (!Popup::init(W, H)) return false;
        this->setID("tempo-popup"_spr);
        m_editor = editor;
        auto level = editor->m_editorLayer->m_level;
        m_tempo = tempos::load(level);
        m_path = tempos::fileOf(level);

        label(m_mainLayer, "BPM", "goldFont.fnt", {30.f, H - 22.f}, .8f, WHITE);
        label(m_mainLayer, std::string(level->getSongName()), "bigFont.fnt", {W - EDGE - 4.f, H - 22.f}, .36f, WHITE, {1.f, .5f}, 260.f);

        auto input = [this](float x, float y, float width, float scale, int letters) {
            auto node = TextInput::create(width / scale, "?", "bigFont.fnt");
            node->setScale(scale);
            node->setCommonFilter(CommonFilter::Float);
            node->setMaxCharCount(letters);
            node->setPosition({x, y});
            m_mainLayer->addChild(node, 3);
            return node;
        };
        m_bpmInput = input(EDGE + 42.f, 186.f, 84.f, .85f, 6);
        m_bpmInput->setCallback([this](std::string const& text) {
            m_tempo.bpm = std::clamp(numFromString<float>(text).unwrapOr(0.f), 0.f, 999.f);
            this->changed(false);
        });
        auto push = [this](char const* text, char const* sprite, float x, float w, auto callback) {
            auto face = plate(sprite, w, 25.f, .7f);
            label(face, text, "bigFont.fnt", {w / 2.f, 13.5f}, .4f, WHITE, {.5f, .5f}, w - 10.f);
            button(m_mainLayer, face, {x, 186.f}, callback);
        };
        auto times = [this](float by) {
            if (!m_tempo.isSet() || m_tempo.bpm * by > 999.f || m_tempo.bpm * by < 10.f) return;
            m_tempo.bpm *= by;
            this->changed();
        };
        push("Half", "GJ_button_04.png", 125.f, 44.f, [times] { times(.5f); });
        push("Double", "GJ_button_04.png", 178.f, 54.f, [times] { times(2.f); });
        push("Detect", "GJ_button_01.png", 251.f, 78.f, [this] { this->detect(); });
        push("Tap along", "GJ_button_02.png", 340.f, 92.f, [this] { this->tap(); });

        m_status = label(m_mainLayer, "", "chatFont.fnt", {W / 2.f, 158.f}, .6f, WHITE, {.5f, .5f});

        box(m_mainLayer, "square02b_small.png", {EDGE, WAVE_Y, WAVE_W, WAVE_H}, {0, 0, 0}, 150, .5f);
        m_wave = CCDrawNode::create();
        m_mainLayer->addChild(m_wave, 1);
        m_lines = CCDrawNode::create();
        m_mainLayer->addChild(m_lines, 2);
        m_head = CCDrawNode::create();
        m_mainLayer->addChild(m_head, 3);
        m_numbers = this->area();
        m_empty = label(m_mainLayer, "Reading the song...", "bigFont.fnt", {W / 2.f, WAVE_Y + WAVE_H / 2.f}, .4f, WHITE, {.5f, .5f});
        auto touch = CCNode::create();
        touch->setContentSize({WAVE_W, WAVE_H});
        touch->setAnchorPoint({.5f, .5f});
        button(m_mainLayer, touch, {W / 2.f, WAVE_Y + WAVE_H / 2.f}, [this] { this->clickWave(); })->m_animationEnabled = false;

        // Bottom left: exactly where the first beat is
        label(m_mainLayer, "First beat", "bigFont.fnt", {EDGE + 2.f, 27.f}, .34f, WHITE);
        m_firstInput = input(EDGE + 92.f, 27.f, 50.f, .55f, 7);
        m_firstInput->setCallback([this](std::string const& text) {
            m_tempo.firstBeat = std::clamp(numFromString<float>(text).unwrapOr(0.f), -60.f, 3600.f);
            this->changed(false);
        });
        label(m_mainLayer, "sec", "bigFont.fnt", {EDGE + 121.f, 27.f}, .28f, WHITE);

        m_controls = this->area();
        // Start with a bit of the song before the first beat
        m_from = std::max(0.f, m_tempo.firstBeat - .5f);
        this->showInputs();
        this->rebuildControls();
        this->redrawLines();
        this->say(m_tempo.isSet() ? "Click the wave where a bar starts" : "Type the BPM, detect it, or tap along");
        this->readInBackground();
        this->scheduleUpdate();
        return true;
    }

    void TempoPopup::onClose(CCObject* sender) {
        m_player.stop();
        if (m_reading) m_reading->cancel = true;
        this->unscheduleUpdate();
        if (auto res = Mod::get()->saveData(); !res) log::warn("Couldn't save the tempo: {}", res.unwrapErr());
        Popup::onClose(sender);
    }

    void TempoPopup::say(std::string const& text, ccColor3B color) {
        m_status->setString(text.c_str());
        m_status->limitLabelWidth(W - EDGE * 2.f, .6f, .1f);
        m_status->setColor(color);
    }

    void TempoPopup::readInBackground() {
        std::error_code error;
        if (m_path.empty() || !std::filesystem::exists(std::filesystem::path(reinterpret_cast<char8_t const*>(m_path.c_str())), error)) {
            m_empty->setString("Download this song first");
            return;
        }
        m_reading = std::make_shared<Reading>();
        auto system = FMODAudioEngine::get()->m_system;
        // The thread only holds on to the flag. The window may be gone by the time it's done.
        std::thread([system, path = m_path, reading = m_reading, self = WeakRef(this)]() mutable {
            auto result = readSong(system, path, reading->cancel);
            std::shared_ptr<tempo::Onsets const> onsets;
            if (result) onsets = std::make_shared<tempo::Onsets const>(std::move(result).unwrap());
            Loader::get()->queueInMainThread([reading, onsets, self = std::move(self)] {
                if (reading->cancel) return;
                auto popup = self.lock();
                if (!popup) return;
                popup->m_onsets = onsets;
                popup->m_empty->setString(onsets ? "" : "Couldn't read this song");
                popup->redrawWave();
                if (popup->m_detectWhenRead) popup->detect();
            });
        }).detach();
    }

    void TempoPopup::detect() {
        if (m_busy) return;
        if (!m_onsets) {
            // Not read yet, or it can't be
            std::string why = m_empty->getString();
            m_detectWhenRead = why.starts_with("Reading");
            this->say(m_detectWhenRead ? "Reading the song..." : why, m_detectWhenRead ? WHITE : ccColor3B {255, 120, 120});
            return;
        }
        m_detectWhenRead = false;
        m_busy = true;
        m_taps.clear();
        this->say("Listening for the beat...");
        std::thread([onsets = m_onsets, reading = m_reading, bar = m_tempo.perBar, self = WeakRef(this)]() mutable {
            auto result = tempo::detect(*onsets, bar);
            Loader::get()->queueInMainThread([reading, result, self = std::move(self)] {
                if (reading->cancel) return;
                if (auto popup = self.lock()) popup->found(result);
            });
        }).detach();
    }

    void TempoPopup::found(tempo::Result result) {
        m_busy = false;
        if (result.bpm <= 0.f) {
            this->say("Couldn't find a steady beat. Try tapping along.", {255, 200, 90});
            return;
        }
        m_tempo.bpm = result.bpm;
        m_tempo.firstBeat = std::round(result.firstBeat * 1000.f) / 1000.f;
        if (!m_player.isPlaying()) m_from = std::max(0.f, m_tempo.firstBeat - .5f);
        this->changed();
        this->redrawWave();
        if (result.sure) this->say("Found it! Press play to check the clicks", {120, 255, 120});
        else this->say("Not completely sure. Press play to check, or try Half and Double", {255, 200, 90});
    }

    void TempoPopup::tap() {
        if (m_busy) return;
        if (!m_player.isPlaying()) {
            this->togglePlay();
            if (m_player.isPlaying()) this->say("Now press it on every beat");
            return;
        }
        double now = m_player.time();
        // After a pause it's a new try
        if (!m_taps.empty() && (now - m_taps.back() > 2.5 || now < m_taps.back())) m_taps.clear();
        m_taps.push_back(now);
        if (m_taps.size() < 4) this->say(fmt::format("Keep going... {}", 4 - m_taps.size()));
        else this->say(fmt::format("About {:.0f} BPM. Stop tapping when you're done", tempo::fromTaps(m_taps, nullptr)));
    }

    void TempoPopup::finishTaps() {
        auto taps = std::move(m_taps);
        m_taps.clear();
        if (taps.size() < 4) return;
        if (!m_onsets) {
            float bpm = tempo::fromTaps(taps, nullptr);
            this->found({bpm, static_cast<float>(taps.front()), true});
            return;
        }
        m_busy = true;
        this->say("Finding the exact BPM...");
        std::thread([onsets = m_onsets, reading = m_reading, taps, bar = m_tempo.perBar, self = WeakRef(this)]() mutable {
            tempo::Result result;
            result.bpm = tempo::fromTaps(taps, onsets.get());
            result.firstBeat = tempo::findFirstBeat(*onsets, result.bpm, bar);
            result.sure = true;
            Loader::get()->queueInMainThread([reading, result, self = std::move(self)] {
                if (reading->cancel) return;
                if (auto popup = self.lock()) popup->found(result);
            });
        }).detach();
    }

    void TempoPopup::togglePlay() {
        if (m_player.isPlaying()) {
            m_player.stop();
            this->finishTaps();
        }
        else if (m_editor->m_playbackActive) {
            this->say("Stop the editor's music first", {255, 200, 90});
        }
        else if (!m_player.play(m_path, m_from)) {
            this->say("Couldn't play this song", {255, 120, 120});
        }
        later(this, [](TempoPopup* self) { self->rebuildControls(); });
    }

    void TempoPopup::scroll(float seconds) {
        float last = m_onsets ? std::max(0.f, static_cast<float>(m_onsets->seconds()) - SHOWN) : 0.f;
        m_from = std::clamp(m_from + seconds, 0.f, last);
        if (m_player.isPlaying()) m_player.play(m_path, m_from);
        m_taps.clear();
        this->redrawWave();
        this->redrawLines();
    }

    void TempoPopup::clickWave() {
        float x = m_mainLayer->convertToNodeSpace(getMousePos()).x;
        double time = m_from + std::clamp((x - EDGE) / WAVE_W, 0.f, 1.f) * SHOWN;
        // Jump to the strongest sound right next to the click, nobody can hit it exactly
        if (m_onsets) {
            int middle = static_cast<int>((time - m_onsets->start) * tempo::PER_SECOND), best = -1;
            for (int i = std::max(0, middle - 5); i <= middle + 5 && i < static_cast<int>(m_onsets->all.size()); i++) {
                if (best < 0 || m_onsets->all[i] > m_onsets->all[best]) best = i;
            }
            if (best >= 0 && m_onsets->all[best] > 0.f) time = m_onsets->start + best / tempo::PER_SECOND;
        }
        if (m_tempo.isSet()) {
            // It's the start of a bar, so count back to the first one in the song
            double bar = m_tempo.length() * m_tempo.perBar;
            time = std::fmod(std::max(0.0, time), bar);
        }
        m_tempo.firstBeat = static_cast<float>(std::round(time * 1000.0) / 1000.0);
        this->changed();
    }

    void TempoPopup::changed(bool inputs) {
        tempos::save(m_editor->m_editorLayer->m_level, m_tempo);
        if (m_tempo.isSet()) Mod::get()->setSavedValue<double>("last-bpm", m_tempo.bpm);
        if (inputs) this->showInputs();
        m_player.tempoChanged();
        if (auto ruler = BeatRuler::get()) ruler->refresh();
        this->redrawLines();
    }

    void TempoPopup::showInputs() {
        auto tidy = [](float value, int decimals) {
            auto text = fmt::format("{:.{}f}", value, decimals);
            while (text.ends_with('0')) text.pop_back();
            if (text.ends_with('.')) text.pop_back();
            return text;
        };
        m_bpmInput->setString(m_tempo.bpm > 0.f ? tidy(m_tempo.bpm, 2) : "");
        m_firstInput->setString(tidy(m_tempo.firstBeat, 3));
    }

    void TempoPopup::redrawWave() {
        m_wave->clear();
        if (!m_onsets || m_onsets->level.empty()) return;
        auto const& level = m_onsets->level;
        static constexpr int COLUMNS = 186;
        float loudest = std::max(.02f, *std::ranges::max_element(level));
        float middle = WAVE_Y + WAVE_H / 2.f, half = WAVE_H / 2.f - 4.f;
        for (int i = 0; i < COLUMNS; i++) {
            int from = static_cast<int>((m_from + SHOWN * i / COLUMNS - m_onsets->start) * tempo::PER_SECOND);
            int to = static_cast<int>((m_from + SHOWN * (i + 1) / COLUMNS - m_onsets->start) * tempo::PER_SECOND);
            float most = 0.f;
            for (int n = std::max(0, from); n <= to && n < static_cast<int>(level.size()); n++) most = std::max(most, level[n]);
            float high = std::max(.5f, std::pow(most / loudest, .6f) * half);
            rect(m_wave, EDGE + WAVE_W * i / COLUMNS + .3f, middle - high, WAVE_W / COLUMNS - .6f, high * 2.f, {.3f, .75f, 1.f, .9f});
        }
    }

    void TempoPopup::redrawLines() {
        m_lines->clear();
        m_numbers->removeAllChildren();
        auto clock = [](float time) {
            int seconds = static_cast<int>(time);
            return fmt::format("{}:{:02}", seconds / 60, seconds % 60);
        };
        label(m_numbers, clock(m_from), "chatFont.fnt", {EDGE + 3.f, WAVE_Y + 5.5f}, .45f, WHITE);
        label(m_numbers, clock(m_from + SHOWN), "chatFont.fnt", {W - EDGE - 3.f, WAVE_Y + 5.5f}, .45f, WHITE, {1.f, .5f});
        if (!m_tempo.isSet()) return;
        double length = m_tempo.length();
        // Faster than this the lines would cover the whole wave
        bool beats = length / SHOWN * WAVE_W > 4.0;
        for (int beat = static_cast<int>(std::ceil((m_from - m_tempo.firstBeat) / length));; beat++) {
            double time = m_tempo.firstBeat + beat * length;
            if (time > m_from + SHOWN) break;
            float x = waveX(time, m_from);
            int bar = static_cast<int>(std::floor(double(beat) / m_tempo.perBar));
            if (beat == bar * m_tempo.perBar) {
                rect(m_lines, x - .6f, WAVE_Y + 1.f, 1.2f, WAVE_H - 2.f, {1.f, .85f, .25f, 1.f});
                if (beat >= 0 && x < W - EDGE - 14.f) {
                    label(m_numbers, std::to_string(bar + 1), "chatFont.fnt", {x + 2.5f, WAVE_Y + WAVE_H - 6.f}, .5f, {255, 225, 110});
                }
            }
            else if (beats) rect(m_lines, x - .35f, WAVE_Y + 1.f, .7f, WAVE_H - 2.f, {1.f, 1.f, 1.f, .55f});
        }
    }

    void TempoPopup::rebuildControls() {
        m_controls->removeAllChildren();
        float y = 62.f;

        // Moving through the song
        auto back = icon("GJ_arrow_03_001.png", 17.f);
        button(m_controls, back, {EDGE + 9.f, y}, [this] { this->scroll(-SHOWN * .75f); });
        auto next = icon("GJ_arrow_03_001.png", 17.f);
        next->setFlipX(true);
        button(m_controls, next, {W - EDGE - 9.f, y}, [this] { this->scroll(SHOWN * .75f); });

        bool playing = m_player.isPlaying();
        auto face = plate(playing ? "GJ_button_06.png" : "GJ_button_01.png", 64.f, 22.f);
        label(face, playing ? "Stop" : "Play", "bigFont.fnt", {32.f, 12.f}, .4f, WHITE, {.5f, .5f});
        button(m_controls, face, {W / 2.f, y}, [this] { this->togglePlay(); });

        auto check = [this](float x, float y, char const* text, bool on, char const* key, float width, bool ruler) {
            button(m_controls, icon(on ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png", 16.f), {x, y}, [this, on, key, ruler] {
                Mod::get()->setSavedValue(key, !on);
                if (ruler && BeatRuler::get()) BeatRuler::get()->redrawSoon();
                later(this, [](TempoPopup* self) { self->rebuildControls(); });
            });
            label(m_controls, text, "bigFont.fnt", {x + 11.f, y + .5f}, .32f, WHITE, {0.f, .5f}, width);
        };
        check(W / 2.f + 48.f, y, "Clicks", Mod::get()->getSavedValue<bool>("beat-clicks", true), "beat-clicks", 60.f, false);
        check(296.f, 27.f, "Ruler", BeatRuler::shown(), "beat-ruler", 32.f, true);
        check(351.f, 27.f, "Lines", BeatRuler::linesShown(), "beat-lines", 26.f, true);

        // Beats per bar
        auto bar = [this](int by) {
            m_tempo.perBar = std::clamp(m_tempo.perBar + by, 1, 16);
            this->changed();
            later(this, [](TempoPopup* self) { self->rebuildControls(); });
        };
        button(m_controls, icon("GJ_arrow_03_001.png", 13.f), {178.f, 27.f}, [bar] { bar(-1); });
        label(m_controls, fmt::format("{} beats a bar", m_tempo.perBar), "bigFont.fnt", {225.f, 27.5f}, .32f, WHITE, {.5f, .5f}, 74.f);
        auto more = icon("GJ_arrow_03_001.png", 13.f);
        more->setFlipX(true);
        button(m_controls, more, {272.f, 27.f}, [bar] { bar(1); });
    }

    void TempoPopup::update(float) {
        bool playing = m_player.isPlaying();
        m_head->clear();
        if (!playing) {
            // It reached the end by itself
            if (m_wasPlaying) {
                m_player.stop();
                this->finishTaps();
                this->rebuildControls();
            }
            m_wasPlaying = false;
            return;
        }
        m_wasPlaying = true;
        // No clicks while tapping, they'd only lead you along
        m_player.update(m_tempo, m_taps.empty() && Mod::get()->getSavedValue<bool>("beat-clicks", true));

        double now = m_player.time();
        if (!m_taps.empty() && now - m_taps.back() > 2.5) this->finishTaps();
        if (now > m_from + SHOWN) {
            m_from = static_cast<float>(now);
            this->redrawWave();
            this->redrawLines();
        }
        float x = waveX(now, m_from);
        if (x >= EDGE && x <= W - EDGE) rect(m_head, x - .7f, WAVE_Y, 1.4f, WAVE_H, {1.f, .25f, .25f, 1.f});
    }
}
