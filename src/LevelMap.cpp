#include "LevelMap.hpp"
#include "Ui.hpp"

#include <algorithm>
#include <ranges>
#include <cvolton.level-id-api/EditorIDs.hpp>

using namespace geode::prelude;

namespace sylen {
    namespace {
        BarOverlay* s_overlay = nullptr;

        CCPoint screenCenter() {
            return CCDirector::get()->getWinSize() / 2.f;
        }
    }

    std::string levelKey(GJGameLevel* level) {
        int id = EditorIDs::getID(level);
        return id ? std::to_string(id) : "name:" + std::string(level->m_levelName);
    }

    matjson::Value loadFor(GJGameLevel* level, char const* what) {
        auto all = Mod::get()->getSavedValue<matjson::Value>(what, matjson::Value::object());
        auto mine = all.get(levelKey(level));
        return mine && mine.unwrap().isArray() ? mine.unwrap() : matjson::Value::array();
    }

    void saveFor(GJGameLevel* level, char const* what, matjson::Value list) {
        auto all = Mod::get()->getSavedValue<matjson::Value>(what, matjson::Value::object());
        all[levelKey(level)] = std::move(list);
        Mod::get()->setSavedValue(what, all);
        // Written right away, so a crash can't lose anything
        if (auto res = Mod::get()->saveData(); !res) log::warn("Couldn't save {}: {}", what, res.unwrapErr());
    }

    namespace bookmarks {
        std::vector<Bookmark> load(GJGameLevel* level) {
            std::vector<Bookmark> list;
            for (auto const& item : loadFor(level, "bookmarks")) {
                Bookmark mark;
                mark.name = item["name"].asString().unwrapOr("Bookmark");
                mark.x = static_cast<float>(item["x"].asDouble().unwrapOr(0.0));
                mark.y = static_cast<float>(item["y"].asDouble().unwrapOr(0.0));
                mark.zoom = static_cast<float>(item["zoom"].asDouble().unwrapOr(1.0));
                if (!std::isfinite(mark.x) || !std::isfinite(mark.y) || !(mark.zoom > 0.f)) continue;
                list.push_back(std::move(mark));
            }
            std::ranges::stable_sort(list, {}, &Bookmark::x);
            return list;
        }

        void save(GJGameLevel* level, std::vector<Bookmark> list) {
            auto json = matjson::Value::array();
            for (auto const& mark : list) {
                auto item = matjson::Value::object();
                item["name"] = mark.name;
                item["x"] = mark.x;
                item["y"] = mark.y;
                item["zoom"] = mark.zoom;
                json.push(item);
            }
            saveFor(level, "bookmarks", std::move(json));
            if (s_overlay) s_overlay->refresh();
        }

        Bookmark here(EditorUI* editor, std::string name) {
            auto layer = editor->m_editorLayer->m_objectLayer;
            auto center = layer->convertToNodeSpace(screenCenter());
            return {std::move(name), center.x, center.y, layer->getScale()};
        }

        std::string freeName(std::vector<Bookmark> const& list) {
            for (int i = 1;; i++) {
                auto name = fmt::format("Bookmark {}", i);
                if (std::ranges::find(list, name, &Bookmark::name) == list.end()) return name;
            }
        }

        void quickAdd(EditorUI* editor) {
            auto level = editor->m_editorLayer->m_level;
            auto list = load(level);
            auto name = freeName(list);
            list.push_back(here(editor, name));
            save(level, std::move(list));
            Notification::create(fmt::format("Added {}", name), NotificationIcon::Success, 1.f)->show();
        }

        void jump(EditorUI* editor, bool forward) {
            auto list = load(editor->m_editorLayer->m_level);
            if (list.empty()) {
                Notification::create("No bookmarks in this level yet", NotificationIcon::Info, 1.f)->show();
                return;
            }
            // The nearest one in that direction, starting over at the end
            float now = here(editor, "").x;
            Bookmark const* target = forward ? &list.front() : &list.back();
            if (forward) {
                for (auto const& mark : list) {
                    if (mark.x > now + 2.f) { target = &mark; break; }
                }
            }
            else {
                for (auto const& mark : list | std::views::reverse) {
                    if (mark.x < now - 2.f) { target = &mark; break; }
                }
            }
            moveCamera(editor, {target->x, target->y}, target->zoom);
            Notification::create(target->name, NotificationIcon::None, .6f)->show();
        }
    }

    void moveCamera(EditorUI* editor, CCPoint center, float zoom) {
        auto layer = editor->m_editorLayer->m_objectLayer;
        // Stop any smooth scrolling, or it would carry on from the new place
        editor->m_panVelocityX = 0.f;
        editor->m_panVelocityY = 0.f;

        if (std::abs(layer->getScale() - zoom) > .001f) editor->updateZoom(zoom);
        auto parent = layer->getParent();
        auto from = parent->convertToNodeSpace(layer->convertToWorldSpace(center));
        auto to = parent->convertToNodeSpace(screenCenter());
        layer->setPosition(layer->getPosition() + to - from);
        editor->constrainGameLayerPosition();
        editor->updateSlider();
    }

    Load Load::measure(LevelEditorLayer* layer) {
        constexpr float ROW = 80.f;
        constexpr int MAX_COLUMNS = 20000, MAX_ROWS = 100;

        Load load;
        auto screen = CCDirector::get()->getWinSize();
        std::vector<std::pair<int, int>> spots;
        auto objects = layer->m_objects;
        if (!objects) return load;
        spots.reserve(objects->count());

        int rows = 1, columns = 1;
        for (auto object : CCArrayExt<GameObject*>(objects)) {
            auto pos = object->getPosition();
            if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) continue;
            load.length = std::max(load.length, pos.x);
            if (object->isTrigger()) continue; // invisible in the game
            int column = std::clamp(static_cast<int>(std::clamp(pos.x / STEP, 0.f, 1e6f)), 0, MAX_COLUMNS - 1);
            int row = std::clamp(static_cast<int>(std::clamp(pos.y / ROW, 0.f, 1e6f)), 0, MAX_ROWS - 1);
            columns = std::max(columns, column + 1);
            rows = std::max(rows, row + 1);
            spots.emplace_back(column, row);
        }

        // Running totals, so counting any rectangle takes four lookups
        std::vector<int> total((columns + 1) * (rows + 1), 0);
        auto cell = [&](int c, int r) -> int& { return total[r * (columns + 1) + c]; };
        for (auto [c, r] : spots) cell(c + 1, r + 1)++;
        for (int r = 1; r <= rows; r++) {
            for (int c = 1; c <= columns; c++) cell(c, r) += cell(c - 1, r) + cell(c, r - 1) - cell(c - 1, r - 1);
        }

        int wide = std::max(1, static_cast<int>(std::ceil(screen.width / STEP)));
        int high = std::max(1, static_cast<int>(std::ceil(screen.height / ROW)));
        load.columns.resize(columns, 0);
        for (int c = 0; c < columns; c++) {
            int right = std::min(columns, c + wide);
            // The camera follows the player up and down, so take the fullest height
            for (int r = 0; r == 0 || r + high <= rows; r++) {
                int top = std::min(rows, r + high);
                int count = cell(right, top) - cell(c, top) - cell(right, r) + cell(c, r);
                load.columns[c] = std::max(load.columns[c], count);
                if (count > load.most) {
                    load.most = count;
                    load.mostAt = CCPoint(c * STEP + screen.width / 2.f, r * ROW + screen.height / 2.f);
                }
            }
        }
        return load;
    }

    int Load::at(float screenLeft) const {
        if (columns.empty()) return 0;
        int index = static_cast<int>(std::clamp(screenLeft / STEP, 0.f, 1e6f));
        return index < static_cast<int>(columns.size()) ? columns[index] : 0;
    }

    float Load::heat(float screenLeft) const {
        // Compared with the busiest spot. Small levels don't turn red just for having a busiest spot.
        return at(screenLeft) / static_cast<float>(std::max(most, 1000));
    }

    ccColor4F heatColor(float heat) {
        struct Stop { float at; ccColor4F color; };
        static constexpr Stop stops[] {
            {0.f, {.2f, .85f, .3f, .0f}},
            {.2f, {.2f, .85f, .3f, .55f}},
            {.5f, {1.f, .85f, .1f, .9f}},
            {.75f, {1.f, .45f, .05f, 1.f}},
            {1.f, {1.f, .05f, .1f, 1.f}},
        };
        heat = std::clamp(heat, 0.f, 1.f);
        for (size_t i = 1; i < std::size(stops); i++) {
            if (heat > stops[i].at) continue;
            auto const& a = stops[i - 1];
            auto const& b = stops[i];
            float t = (heat - a.at) / (b.at - a.at);
            auto mix = [t](float x, float y) { return x + (y - x) * t; };
            return {
                mix(a.color.r, b.color.r), mix(a.color.g, b.color.g), mix(a.color.b, b.color.b), mix(a.color.a, b.color.a)
            };
        }
        return stops[std::size(stops) - 1].color;
    }

    BarOverlay* BarOverlay::create(EditorUI* editor) {
        auto ret = new BarOverlay();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    BarOverlay* BarOverlay::get() {
        return s_overlay;
    }

    BarOverlay::~BarOverlay() {
        if (s_overlay == this) s_overlay = nullptr;
    }

    bool BarOverlay::lagMapOn() {
        return Mod::get()->getSavedValue<bool>("lag-map", false);
    }

    bool BarOverlay::init(EditorUI* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        s_overlay = this;
        this->setID("position-bar-overlay"_spr);
        m_draw = CCDrawNode::create();
        this->addChild(m_draw);
        m_bookmarks = bookmarks::load(editor->m_editorLayer->m_level);
        this->schedule(schedule_selector(BarOverlay::tick), .25f);
        return true;
    }

    void BarOverlay::refresh() {
        m_bookmarks = bookmarks::load(m_editor->m_editorLayer->m_level);
        m_sinceMeasure = 1000.f;
        m_stale = true;
        if (!lagMapOn() && m_bookmarks.empty()) m_draw->clear();
    }

    float BarOverlay::thumbX() {
        auto thumb = m_editor->m_positionSlider->m_touchLogic->m_thumb;
        return this->convertToNodeSpace(thumb->getParent()->convertToWorldSpace(thumb->getPosition())).x;
    }

    // The game and other mods each have their own idea of how the bar follows the level. Rather
    // than copying their math, move the camera, look where the handle ends up, and put it back.
    // It all happens between two frames, so nothing moves on screen.
    bool BarOverlay::learnBar() {
        auto slider = m_editor->m_positionSlider;
        auto layer = m_editor->m_editorLayer->m_objectLayer;
        auto before = layer->getPosition();
        float scale = layer->getScale();

        slider->setValue(0.f);
        m_barLeft = this->thumbX();
        slider->setValue(1.f);
        m_barRight = this->thumbX();

        auto look = [&](float cameraLeft) {
            layer->setPosition({-cameraLeft * scale, before.y});
            m_editor->updateSlider();
            return this->thumbX();
        };
        bool learned = false;
        float first = look(0.f);
        for (float distance = std::max(400.f, m_load.length / 2.f); distance >= 50.f; distance /= 2.f) {
            float second = look(distance);
            if (second >= m_barRight - .01f) continue; // ran off the end of the bar
            m_start = first;
            m_perUnit = (second - first) / distance;
            learned = m_perUnit > 0.f;
            break;
        }
        layer->setPosition(before);
        m_editor->updateSlider();
        return learned;
    }

    void BarOverlay::tick(float dt) {
        m_sinceMeasure += dt;
        auto slider = m_editor->m_positionSlider;
        auto editorLayer = m_editor->m_editorLayer;
        bool lagMap = lagMapOn();
        if (!lagMap && m_bookmarks.empty()) return;
        if (!slider || !slider->isVisible() || !slider->m_touchLogic || !slider->m_touchLogic->m_thumb) return;
        // Leave everything alone while something is moving
        if (m_editor->m_playbackActive || editorLayer->m_playbackMode != PlaybackMode::Not) return;
        if (slider->m_touchLogic->m_activateThumb) return;

        auto layer = editorLayer->m_objectLayer;
        auto position = layer->getPosition();
        float scale = layer->getScale();
        bool still = position == m_lastPosition;
        m_lastPosition = position;
        if (!still) return;

        if (m_sinceMeasure >= 3.f) {
            m_load = Load::measure(editorLayer);
            m_sinceMeasure = 0.f;
            m_stale = true;
        }
        if (scale != m_lastScale) m_stale = true;
        if (!m_stale) return;
        m_lastScale = scale;
        m_stale = false;
        if (this->learnBar()) this->redraw();
        else m_draw->clear();
    }

    void BarOverlay::redraw() {
        m_draw->clear();
        float width = m_barRight - m_barLeft;
        if (width <= 0.f) return;
        // The middle of the handle is the middle of the bar
        auto thumb = m_editor->m_positionSlider->m_touchLogic->m_thumb;
        float middle = this->convertToNodeSpace(thumb->getParent()->convertToWorldSpace(thumb->getPosition())).y;

        if (lagMapOn()) {
            constexpr int PIECES = 100;
            for (int i = 0; i < PIECES; i++) {
                float x = m_barLeft + width * i / PIECES;
                float from = (x - m_start) / m_perUnit;
                float to = from + width / PIECES / m_perUnit;
                // One piece can cover a lot of level, so show the worst of it
                float heat = 0.f;
                for (float at = from; at < to + Load::STEP; at += Load::STEP) heat = std::max(heat, m_load.heat(std::min(at, to)));
                if (to < 0.f || heat <= .02f) continue;
                ui::rect(m_draw, x, middle - 2.5f, width / PIECES + .1f, 5.f, heatColor(heat));
            }
        }

        float half = CCDirector::get()->getWinSize().width / 2.f / m_lastScale;
        for (auto const& mark : m_bookmarks) {
            float x = std::clamp(m_start + (mark.x - half) * m_perUnit, m_barLeft, m_barRight);
            CCPoint shape[] {{x - 3.5f, middle + 11.f}, {x, middle + 5.f}, {x + 3.5f, middle + 11.f}};
            m_draw->drawPolygon(shape, 3, {.35f, 1.f, 1.f, 1.f}, .5f, {0.f, 0.f, 0.f, 1.f});
        }
    }
}
