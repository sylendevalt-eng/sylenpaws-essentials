#include "ToolsPopup.hpp"
#include "Cascade.hpp"
#include "Checker.hpp"
#include "EffectsPopup.hpp"
#include "Notes.hpp"
#include "PathTool.hpp"
#include "StructurePopup.hpp"
#include "Symmetry.hpp"
#include "TempoPopup.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        // Everything is measured from the bottom left of the window
        constexpr float W = 380.f, H = 296.f, EDGE = 14.f;
        constexpr float PAD = 34.f, PAD_Y = 263.f, PAD_ROW = 50.f, PAD_STEP = 70.4f;
        constexpr float MAP_Y = 128.f, MAP_H = 42.f, MAP_W = W - EDGE * 2;
        constexpr float LIST_Y = 14.f, LIST_H = 94.f, ROW = 28.f, CELL = 170.f;
        constexpr int PER_PAGE = 6;

        std::string withCommas(int number) {
            auto text = std::to_string(number);
            for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(i, ",");
            return text;
        }
    }

    ToolsPopup* ToolsPopup::create(EditorUI* editor) {
        auto ret = new ToolsPopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool ToolsPopup::init(EditorUI* editor) {
        if (!Popup::init(W, H)) return false;
        this->setID("tools-popup"_spr);
        m_editor = editor;
        m_load = Load::measure(editor->m_editorLayer);
        m_bookmarks = bookmarks::load(editor->m_editorLayer->m_level);

        m_pads = this->area();

        // The whole level as one strip. Clicking it goes there.
        box(m_mainLayer, "square02b_small.png", {EDGE, MAP_Y, MAP_W, MAP_H}, {0, 0, 0}, 130, .5f);
        m_map = CCDrawNode::create();
        m_mainLayer->addChild(m_map, 2);
        auto touch = CCNode::create();
        touch->setContentSize({MAP_W, MAP_H});
        touch->setAnchorPoint({.5f, .5f});
        button(m_mainLayer, touch, {W / 2.f, MAP_Y + MAP_H / 2.f}, [this] { this->clickMap(); })->m_animationEnabled = false;
        label(m_mainLayer, "Click the map to go there", "chatFont.fnt", {EDGE + 3.f, 117.5f}, .55f, WHITE);
        if (m_load.most) {
            auto face = plate("GJ_button_01.png", 32.f, 16.f, .45f);
            label(face, "Go", "goldFont.fnt", {16.f, 9.f}, .42f, WHITE, {.5f, .5f});
            button(m_mainLayer, face, {W - EDGE - 16.f, 117.5f}, [this] {
                this->goTo(m_load.mostAt, m_editor->m_editorLayer->m_objectLayer->getScale());
            });
            label(
                m_mainLayer, fmt::format("Busiest: {} objects on screen", withCommas(m_load.most)), "bigFont.fnt",
                {W - EDGE - 38.f, 118.f}, .29f, WHITE, {1.f, .5f}, 190.f
            );
        }

        box(m_mainLayer, "square02b_001.png", {EDGE, LIST_Y, MAP_W, LIST_H}, BROWN, 255);
        m_list = this->area();

        this->rebuildPads();
        this->rebuildList();
        this->redrawMap();
        return true;
    }

    void ToolsPopup::rebuildPads() {
        m_pads->removeAllChildren();
        auto pad = [this](int slot, char const* name, bool on, CCNode* picture, geode::Function<void()> callback) {
            // Two rows of five
            float x = EDGE + PAD_STEP * (slot % 5 + .5f), y = PAD_Y - (slot / 5) * PAD_ROW;
            auto face = CCNode::create();
            face->setContentSize({PAD, PAD});
            face->setAnchorPoint({.5f, .5f});
            box(face, on ? "GJ_button_02.png" : "GJ_button_01.png", {0.f, 0.f, PAD, PAD}, WHITE, 255, .9f);
            picture->setPosition({PAD / 2.f, PAD / 2.f + .5f});
            face->addChild(picture, 2);
            button(m_pads, face, {x, y}, std::move(callback));
            label(m_pads, name, "bigFont.fnt", {x, y - 24.f}, .33f, on ? PICKED : WHITE, {.5f, .5f}, PAD_STEP - 4.f);
        };

        pad(0, "Effects", false, icon(kindIcon(Kind::Shake), 25.f), [this] {
            auto editor = m_editor;
            this->closeThen([&] {
                if (auto popup = EffectsPopup::create(editor)) popup->show();
            });
        });

        auto made = structures::load(m_editor->m_editorLayer->m_level);
        pad(2, made.empty() ? "Structures" : fmt::format("Structures ({})", made.size()).c_str(), false, icon("edit_eMoveComBtn_001.png", 25.f), [this] {
            auto editor = m_editor;
            float length = m_load.length;
            this->closeThen([&] {
                if (auto popup = StructuresPopup::create(editor, length)) popup->show();
            });
        });

        // The same block three times, each a bit further along
        auto stairs = CCDrawNode::create();
        stairs->setContentSize({24.f, 20.f});
        stairs->setAnchorPoint({.5f, .5f});
        for (int i = 0; i < 3; i++) {
            rect(stairs, i * 8.5f - .8f, i * 5.5f - .3f, 8.1f, 8.6f, {0.f, 0.f, 0.f, 1.f});
            rect(stairs, i * 8.5f + .2f, i * 5.5f + .7f, 6.1f, 6.6f, {1.f, .85f, .25f, .45f + i * .275f});
        }
        pad(3, "Cascade", false, stairs, [this] {
            auto editor = m_editor;
            this->closeThen([&] {
                if (auto popup = CascadePopup::create(editor)) popup->show();
            });
        });

        // Two halves with the line between them
        auto halves = CCDrawNode::create();
        halves->setContentSize({24.f, 20.f});
        halves->setAnchorPoint({.5f, .5f});
        for (int side : {-1, 1}) {
            CCPoint back[] {{12.f + side * 2.5f, -1.f}, {12.f + side * 13.f, -1.f}, {12.f + side * 2.5f, 21.f}};
            CCPoint front[] {{12.f + side * 3.5f, .3f}, {12.f + side * 11.2f, .3f}, {12.f + side * 3.5f, 17.f}};
            halves->drawPolygon(back, 3, {0.f, 0.f, 0.f, 1.f}, 0.f, {0.f, 0.f, 0.f, 0.f});
            halves->drawPolygon(front, 3, side < 0 ? ccColor4F {1.f, 1.f, 1.f, 1.f} : ccColor4F {.35f, 1.f, 1.f, 1.f}, 0.f, {0.f, 0.f, 0.f, 0.f});
        }
        rect(halves, 11.4f, -1.f, 1.2f, 22.f, {1.f, .35f, .9f, 1.f});
        pad(4, "Symmetry", Symmetry::get() && Symmetry::get()->isOn(), halves, [this] {
            auto editor = m_editor;
            this->closeThen([&] {
                if (auto popup = SymmetryPopup::create(editor)) popup->show();
            });
        });

        // A curve with stops on it
        auto curve = CCDrawNode::create();
        curve->setContentSize({24.f, 20.f});
        curve->setAnchorPoint({.5f, .5f});
        auto path = path::line({{0.f, 3.f}, {8.f, 16.f}, {16.f, 4.f}, {24.f, 17.f}}, true);
        for (size_t i = 1; i < path.size(); i++) curve->drawSegment({path[i - 1].x, path[i - 1].y}, {path[i].x, path[i].y}, 1.f, {0.f, 0.f, 0.f, 1.f});
        for (auto const& stop : path::spread(path, 5)) {
            curve->drawDot({stop.at.x, stop.at.y}, 3.2f, {0.f, 0.f, 0.f, 1.f});
            curve->drawDot({stop.at.x, stop.at.y}, 2.3f, {1.f, .85f, .25f, 1.f});
        }
        pad(5, "Path", false, curve, [this] {
            auto editor = m_editor;
            this->closeThen([&] { PathTool::start(editor); });
        });

        // A small piece of the ruler: one bar with its beats
        auto beats = CCDrawNode::create();
        beats->setContentSize({24.f, 20.f});
        beats->setAnchorPoint({.5f, .5f});
        for (int i = 0; i < 5; i++) {
            bool start = i % 4 == 0;
            float high = start ? 20.f : 11.f;
            rect(beats, i * 5.5f - .5f, -.5f, 3.f, high + 1.f, {0.f, 0.f, 0.f, 1.f});
            rect(beats, i * 5.5f, 0.f, 2.f, high, start ? ccColor4F {1.f, .85f, .25f, 1.f} : ccColor4F {1.f, 1.f, 1.f, 1.f});
        }
        auto tempo = tempos::load(m_editor->m_editorLayer->m_level);
        pad(1, tempo.isSet() ? fmt::format("{:.4g} BPM", tempo.bpm).c_str() : "BPM", false, beats, [this] {
            auto editor = m_editor;
            this->closeThen([&] {
                if (auto popup = TempoPopup::create(editor)) popup->show();
            });
        });

        // A little piece of the map itself
        auto bars = CCDrawNode::create();
        bars->setContentSize({24.f, 20.f});
        bars->setAnchorPoint({.5f, .5f});
        float heights[] {6.f, 11.f, 20.f, 14.f};
        float heats[] {.2f, .5f, 1.f, .75f};
        for (int i = 0; i < 4; i++) {
            auto color = heatColor(heats[i]);
            color.a = 1.f;
            rect(bars, i * 6.f, -.5f, 5.5f, heights[i] + 1.f, {0.f, 0.f, 0.f, 1.f});
            rect(bars, i * 6.f + .5f, 0.f, 4.5f, heights[i], color);
        }
        pad(6, "Lag map", BarOverlay::lagMapOn(), bars, [this] {
            bool on = !BarOverlay::lagMapOn();
            Mod::get()->setSavedValue("lag-map", on);
            if (auto overlay = BarOverlay::get()) overlay->refresh();
            Notification::create(
                on ? "Lag map shown on the bar at the top" : "Lag map hidden", NotificationIcon::None, 1.f
            )->show();
            later(this, [](ToolsPopup* self) { self->rebuildPads(); });
        });

        auto list = notes::load(m_editor->m_editorLayer->m_level);
        auto left = std::ranges::count(list, false, &Note::done);
        pad(7, left ? fmt::format("Notes ({})", left).c_str() : "Notes", false, icon("GJ_chatBtn_001.png", 25.f), [this] {
            auto editor = m_editor;
            float length = m_load.length;
            this->closeThen([&] {
                if (auto popup = NotesPopup::create(editor, length)) popup->show();
            });
        });
        pad(8, "Checker", false, icon("GJ_searchIcon_001.png", 23.f), [this] {
            auto editor = m_editor;
            float length = m_load.length;
            this->closeThen([&] {
                if (auto popup = CheckerPopup::create(editor, length)) popup->show();
            });
        });
    }

    void ToolsPopup::redrawMap() {
        m_map->clear();
        auto screen = CCDirector::get()->getWinSize();
        float length = std::max(m_load.length, screen.width);
        float inner = MAP_W - 8.f, left = EDGE + 4.f, bottom = MAP_Y + 4.f, high = MAP_H - 8.f;

        // Taller and redder where more objects are on screen
        constexpr int PIECES = 172;
        for (int i = 0; i < PIECES; i++) {
            float from = length * i / PIECES, to = length * (i + 1) / PIECES, heat = 0.f;
            for (float at = from; at < to + Load::STEP; at += Load::STEP) {
                heat = std::max(heat, m_load.heat(std::min(at, to) - screen.width / 2.f));
            }
            if (heat <= 0.f) continue;
            auto color = heatColor(heat);
            color.a = std::max(color.a, .6f);
            rect(m_map, left + inner * i / PIECES, bottom, inner / PIECES + .1f, std::max(1.f, high * .8f * std::min(heat, 1.f)), color);
        }

        auto place = [&](float x) { return left + inner * std::clamp(x / length, 0.f, 1.f); };
        auto here = bookmarks::here(m_editor, "");
        rect(m_map, place(here.x) - .5f, bottom, 1.f, high, {1.f, 1.f, 1.f, .9f});
        for (auto const& mark : m_bookmarks) {
            float x = place(mark.x);
            CCPoint flag[] {{x, bottom + high}, {x + 7.f, bottom + high - 3.f}, {x, bottom + high - 6.f}};
            rect(m_map, x - .5f, bottom, 1.f, high, {.35f, 1.f, 1.f, 1.f});
            m_map->drawPolygon(flag, 3, {.35f, 1.f, 1.f, 1.f}, 0.f, {0.f, 0.f, 0.f, 0.f});
        }
    }

    void ToolsPopup::clickMap() {
        float length = std::max(m_load.length, CCDirector::get()->getWinSize().width);
        float x = m_mainLayer->convertToNodeSpace(getMousePos()).x;
        float part = std::clamp((x - EDGE - 4.f) / (MAP_W - 8.f), 0.f, 1.f);
        auto here = bookmarks::here(m_editor, "");
        this->goTo({part * length, here.y}, here.zoom);
    }

    void ToolsPopup::goTo(CCPoint center, float zoom) {
        auto editor = m_editor;
        this->closeThen([&] { moveCamera(editor, center, zoom); });
    }

    void ToolsPopup::rebuildList() {
        m_list->removeAllChildren();

        // The last cell is always the one that adds a new bookmark
        int total = static_cast<int>(m_bookmarks.size()) + 1;
        int pages = (total + PER_PAGE - 1) / PER_PAGE;
        m_page = std::clamp(m_page, 0, pages - 1);

        for (int slot = 0; slot < PER_PAGE; slot++) {
            int index = m_page * PER_PAGE + slot;
            if (index >= total) break;
            float x = EDGE + 6.f + (slot % 2) * CELL;
            float y = LIST_Y + LIST_H - 19.f - (slot / 2) * ROW;

            bool add = index == total - 1;
            float wide = add ? CELL - 4.f : CELL - 44.f;
            auto face = CCNode::create();
            face->setContentSize({wide, 24.f});
            face->setAnchorPoint({.5f, .5f});
            box(face, add ? "GJ_button_05.png" : "GJ_button_04.png", {0.f, 0.f, wide, 24.f}, WHITE, 255, .6f);

            if (add) {
                auto plus = icon("GJ_plus3Btn_001.png", 12.f);
                plus->setPosition({14.f, 12.f});
                face->addChild(plus, 2);
                label(face, "Add bookmark here", "bigFont.fnt", {26.f, 13.f}, .35f, WHITE, {0.f, .5f}, wide - 34.f);
                button(m_list, face, {x + wide / 2.f, y}, [this] { this->addBookmark(); });
                continue;
            }

            auto const& mark = m_bookmarks[index];
            label(face, mark.name, "bigFont.fnt", {8.f, 13.f}, .35f, WHITE, {0.f, .5f}, wide - 42.f);
            label(
                face, fmt::format("{}%", percentOf(mark.x, m_load.length)), "bigFont.fnt",
                {wide - 7.f, 13.f}, .28f, PICKED, {1.f, .5f}
            );
            button(m_list, face, {x + wide / 2.f, y}, [this, mark] { this->goTo({mark.x, mark.y}, mark.zoom); });

            size_t which = index;
            button(m_list, icon("GJ_chatBtn_001.png", 16.f), {x + wide + 11.f, y}, [this, which] { this->rename(which); });
            button(m_list, icon("GJ_trashBtn_001.png", 16.f), {x + wide + 30.f, y}, [this, which] { this->remove(which); });
        }

        this->pageArrows(m_list, LIST_Y + LIST_H / 2.f, pages, [this, pages](int by) {
            later(this, [pages, by](ToolsPopup* self) {
                self->m_page = (self->m_page + by + pages) % pages;
                self->rebuildList();
            });
        });
    }

    void ToolsPopup::changed() {
        std::ranges::stable_sort(m_bookmarks, {}, &Bookmark::x);
        bookmarks::save(m_editor->m_editorLayer->m_level, m_bookmarks);
        this->rebuildList();
        this->redrawMap();
    }

    void ToolsPopup::addBookmark() {
        auto popup = NamePopup::create(
            "Name this spot", bookmarks::freeName(m_bookmarks), "Bookmark name",
            [self = Ref(this)](std::string name) {
                self->m_bookmarks.push_back(bookmarks::here(self->m_editor, name));
                self->changed();
            }
        );
        if (popup) popup->show();
    }

    void ToolsPopup::rename(size_t index) {
        if (index >= m_bookmarks.size()) return;
        auto popup = NamePopup::create(
            "Rename bookmark", m_bookmarks[index].name, "Bookmark name",
            [self = Ref(this), index](std::string name) {
                if (index >= self->m_bookmarks.size()) return;
                self->m_bookmarks[index].name = name;
                self->changed();
            }
        );
        if (popup) popup->show();
    }

    void ToolsPopup::remove(size_t index) {
        if (index >= m_bookmarks.size()) return;
        createQuickPopup(
            "Delete bookmark", fmt::format("Delete <cy>{}</c>?", m_bookmarks[index].name), "Cancel", "Delete",
            [self = Ref(this), index](auto, bool confirmed) {
                if (!confirmed || index >= self->m_bookmarks.size()) return;
                self->m_bookmarks.erase(self->m_bookmarks.begin() + index);
                self->changed();
            }
        );
    }
}
