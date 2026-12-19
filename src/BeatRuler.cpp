#include "BeatRuler.hpp"
#include "Ui.hpp"

using namespace geode::prelude;

namespace sylen {
    namespace {
        BeatRuler* s_ruler = nullptr;
        constexpr float HIGH = 13.f;
        constexpr ccColor4F BAR {1.f, .85f, .25f, 1.f};
    }

    BeatRuler* BeatRuler::create(EditorUI* editor) {
        auto ret = new BeatRuler();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    BeatRuler* BeatRuler::get() {
        return s_ruler;
    }

    BeatRuler::~BeatRuler() {
        if (s_ruler == this) s_ruler = nullptr;
    }

    bool BeatRuler::shown() {
        return Mod::get()->getSavedValue<bool>("beat-ruler", true);
    }

    bool BeatRuler::linesShown() {
        return Mod::get()->getSavedValue<bool>("beat-lines", true);
    }

    bool BeatRuler::init(EditorUI* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        s_ruler = this;
        this->setID("beat-ruler"_spr);
        m_draw = CCDrawNode::create();
        this->addChild(m_draw);
        this->refresh();
        this->scheduleUpdate();
        return true;
    }

    void BeatRuler::refresh() {
        m_tempo = tempos::load(m_editor->m_editorLayer->m_level);
        m_wait = 0.f;
        this->findBeats();
    }

    void BeatRuler::findBeats() {
        auto layer = m_editor->m_editorLayer;
        float end = layer->getLastObjectX() + 1500.f;
        auto beats = beatsUntil(m_tempo, layer->m_levelSettings->m_songOffset, end, [layer](float time) {
            // Platformer levels have no fixed speed, so use the normal one, like effects do
            if (layer->m_levelSettings->m_platformerMode) return time * 311.5801f;
            return layer->posForTime(time).x;
        });
        bool same = std::ranges::equal(beats, m_beats, [](Beat const& a, Beat const& b) {
            return a.x == b.x && a.bar == b.bar && a.start == b.start;
        });
        if (same) return;
        m_beats = std::move(beats);
        m_stale = true;
    }

    void BeatRuler::update(float dt) {
        auto layer = m_editor->m_editorLayer;
        auto objects = layer->m_objectLayer;
        // With the view turned (Tinker can do that) straight lines would be wrong
        auto low = objects->convertToWorldSpace({0.f, 0.f}), high = objects->convertToWorldSpace({0.f, 100.f});
        bool show = shown() && m_tempo.isSet() && !m_editor->m_uiHidden && layer->m_playbackMode == PlaybackMode::Not
            && std::abs(high.x - low.x) < .5f && high.y > low.y;
        this->setVisible(show);
        if (!show) return;

        float scale = objects->getScale(), bottom = m_editor->m_toolbarHeight;
        bool moved = !low.equals(m_drawnAt) || scale != m_drawnScale || bottom != m_drawnBottom;
        m_wait -= dt;
        // Speed portals and the song's start can change, so look again now and then
        if (!moved && m_wait <= 0.f && !m_editor->m_playbackActive) {
            auto before = std::chrono::steady_clock::now();
            this->findBeats();
            float took = std::chrono::duration<float>(std::chrono::steady_clock::now() - before).count();
            m_wait = std::max(1.5f, took * 300.f);
        }
        if (!moved && !m_stale) return;
        m_drawnAt = low;
        m_drawnScale = scale;
        m_drawnBottom = bottom;
        m_stale = false;
        this->redraw();
    }

    void BeatRuler::redraw() {
        m_draw->clear();
        size_t used = 0;
        auto screen = CCDirector::get()->getWinSize();
        float bottom = m_drawnBottom, top = bottom + HIGH;
        ui::rect(m_draw, 0.f, bottom, screen.width, HIGH, {0.f, 0.f, 0.f, .65f});

        auto place = [&](float x) { return m_drawnAt.x + x * m_drawnScale; };
        bool lines = linesShown();

        for (size_t i = 0; i < m_beats.size(); i++) {
            auto const& beat = m_beats[i];
            float x = place(beat.x);
            if (x < -60.f || x > screen.width + 5.f) continue;
            // Speed changes the distance, so look at the neighbor instead of one width for all
            float gap = i + 1 < m_beats.size() ? place(m_beats[i + 1].x) - x : i ? x - place(m_beats[i - 1].x) : 100.f;
            gap = std::abs(gap);
            float bar = gap * m_tempo.perBar;

            if (!beat.start) {
                if (gap < 5.f) continue;
                ui::rect(m_draw, x - .4f, bottom, .8f, 5.f, {1.f, 1.f, 1.f, .7f});
                if (lines && gap >= 9.f) ui::rect(m_draw, x - .25f, top, .5f, screen.height - top, {1.f, 1.f, 1.f, .16f});
                continue;
            }
            // Zoomed out there's only room for some of the bars
            int every = barsPerLabel(bar, 5.f);
            if (((beat.bar - 1) % every + every) % every) continue;
            ui::rect(m_draw, x - .6f, bottom, 1.2f, HIGH, BAR);
            if (lines && bar * every >= 9.f) {
                ui::rect(m_draw, x - .4f, top, .8f, screen.height - top, {BAR.r, BAR.g, BAR.b, .4f});
            }
            int named = barsPerLabel(bar, 26.f);
            if (beat.bar < 1 || (beat.bar - 1) % named) continue;
            if (used == m_labels.size()) {
                auto label = CCLabelBMFont::create("", "chatFont.fnt");
                label->setAnchorPoint({0.f, .5f});
                label->setScale(.5f);
                label->setColor({255, 225, 110});
                this->addChild(label, 1);
                m_labels.push_back(label);
            }
            auto label = m_labels[used++];
            label->setString(std::to_string(beat.bar).c_str());
            label->setPosition({x + 2.5f, bottom + 8.f});
        }
        for (size_t i = 0; i < m_labels.size(); i++) m_labels[i]->setVisible(i < used);
    }
}
