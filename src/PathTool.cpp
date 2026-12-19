#include "PathTool.hpp"
#include "PlaceTools.hpp"
#include "Placer.hpp"
#include "Structures.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        PathTool* s_tool = nullptr;
        // Before the level, but after the editor's own buttons, so zoom and pause still work
        constexpr int MOST = 500, TOUCH = -1, BAR_TOUCH = -300;
    }

    PathTool* PathTool::get() {
        return s_tool;
    }

    PathTool::~PathTool() {
        if (s_tool == this) s_tool = nullptr;
    }

    void PathTool::start(EditorUI* editor) {
        if (s_tool) return;
        auto tool = new PathTool();
        if (!tool->init(editor)) {
            delete tool;
            return;
        }
        tool->autorelease();
        editor->addChild(tool, 500);
    }

    bool PathTool::init(EditorUI* editor) {
        Ref<CCArray> selection = selectedObjects(editor);
        if (!selection->count()) {
            Notification::create("Select the objects for the path first", NotificationIcon::Warning)->show();
            return false;
        }
        if (selection->count() > 2000) {
            Notification::create("That's too much at once, 2,000 objects is the most", NotificationIcon::Warning)->show();
            return false;
        }
        if (!CCLayer::init()) return false;
        s_tool = this;
        m_editor = editor;
        this->setID("path-tool"_spr);
        std::vector<GameObject*> raw;
        for (auto object : CCArrayExt<GameObject*>(selection)) {
            m_objects.push_back(object);
            raw.push_back(object);
        }
        // From left to right, the way they'll be along the path
        std::ranges::stable_sort(m_objects, {}, [](Ref<GameObject> const& object) { return object->getPositionX(); });
        m_bounds = structures::boundsOf(raw);
        // A single object is most likely something to repeat
        m_together = m_objects.size() == 1;
        m_count = m_objects.size() == 1 ? 10 : std::min<int>(MOST, m_objects.size());

        m_barHeight = std::max(editor->m_toolbarHeight, 62.f);
        m_draw = CCDrawNode::create();
        this->addChild(m_draw);
        m_bar = CCNode::create();
        this->addChild(m_bar, 2);
        this->rebuildBar();
        this->setTouchEnabled(true);
        this->scheduleUpdate();
        return true;
    }

    void PathTool::close() {
        this->setTouchEnabled(false);
        this->unscheduleUpdate();
        this->retain();
        this->autorelease();
        this->removeFromParent();
        if (s_tool == this) s_tool = nullptr;
    }

    CCPoint PathTool::toScreen(path::Point point) {
        return this->convertToNodeSpace(m_editor->m_editorLayer->m_objectLayer->convertToWorldSpace({point.x, point.y}));
    }

    path::Point PathTool::toLevel(CCPoint point) {
        auto at = m_editor->m_editorLayer->m_objectLayer->convertToNodeSpace(point);
        return {at.x, at.y};
    }

    std::vector<path::Stop> PathTool::stops() {
        if (m_points.size() < 2) return {};
        return path::spread(path::line(m_points, m_smooth), m_count);
    }

    void PathTool::registerWithTouchDispatcher() {
        CCTouchDispatcher::get()->addTargetedDelegate(this, TOUCH, true);
    }

    bool PathTool::ccTouchBegan(CCTouch* touch, CCEvent*) {
        auto at = touch->getLocation();
        m_dragging = -1;
        if (at.y < m_barHeight) return true;
        float nearest = 12.f;
        for (size_t i = 0; i < m_points.size(); i++) {
            float distance = this->toScreen(m_points[i]).getDistance(this->convertToNodeSpace(at));
            if (distance < nearest) {
                nearest = distance;
                m_dragging = static_cast<int>(i);
            }
        }
        if (m_dragging < 0 && m_points.size() < 100) {
            m_points.push_back(this->toLevel(at));
            m_dragging = static_cast<int>(m_points.size()) - 1;
        }
        m_stale = true;
        return true;
    }

    void PathTool::ccTouchMoved(CCTouch* touch, CCEvent*) {
        if (m_dragging < 0 || m_dragging >= static_cast<int>(m_points.size())) return;
        auto at = touch->getLocation();
        at.y = std::max(at.y, m_barHeight);
        m_points[m_dragging] = this->toLevel(at);
        m_stale = true;
    }

    void PathTool::ccTouchEnded(CCTouch*, CCEvent*) {
        m_dragging = -1;
    }

    void PathTool::ccTouchCancelled(CCTouch*, CCEvent*) {
        m_dragging = -1;
    }

    void PathTool::update(float) {
        // Playtesting or playing music from the keyboard
        if (m_editor->m_editorLayer->m_playbackMode != PlaybackMode::Not) return this->close();
        auto objects = m_editor->m_editorLayer->m_objectLayer;
        auto at = objects->convertToWorldSpace({0.f, 0.f});
        if (!m_stale && at.equals(m_drawnAt) && objects->getScale() == m_drawnScale) return;
        m_stale = false;
        m_drawnAt = at;
        m_drawnScale = objects->getScale();
        this->redraw();
    }

    void PathTool::redraw() {
        m_draw->clear();
        auto line = path::line(m_points, m_smooth);
        for (size_t i = 1; i < line.size(); i++) {
            m_draw->drawSegment(this->toScreen(line[i - 1]), this->toScreen(line[i]), .8f, {.35f, 1.f, 1.f, .9f});
        }
        // Where everything will end up
        auto ends = this->stops();
        auto outline = [&](path::Stop const& stop, CCSize size) {
            CCPoint shape[4];
            float angle = m_turn ? stop.angle : 0.f;
            for (int c = 0; c < 4; c++) {
                path::Point corner {size.width / 2.f * (c == 1 || c == 2 ? 1.f : -1.f), size.height / 2.f * (c > 1 ? 1.f : -1.f)};
                auto p = path::turned(corner, angle);
                shape[c] = this->toScreen({stop.at.x + p.x, stop.at.y + p.y});
            }
            m_draw->drawPolygon(shape, 4, {1.f, .85f, .25f, .2f}, .4f, {1.f, .85f, .25f, .9f});
        };
        for (size_t i = 0; i < ends.size(); i++) {
            if (m_together) outline(ends[i], m_bounds.size);
            else outline(ends[i], structures::boundsOf({m_objects[i % m_objects.size()].data()}).size);
        }
        for (size_t i = 0; i < m_points.size(); i++) {
            m_draw->drawDot(this->toScreen(m_points[i]), 4.5f, {0.f, 0.f, 0.f, 1.f});
            m_draw->drawDot(this->toScreen(m_points[i]), 3.5f, i ? ccColor4F {1.f, 1.f, 1.f, 1.f} : ccColor4F {.4f, 1.f, .4f, 1.f});
        }
    }

    void PathTool::rebuildBar() {
        m_bar->removeAllChildren();
        auto screen = CCDirector::get()->getWinSize();
        float middle = screen.width / 2.f;
        // Covers the toolbar, and catches the clicks on it
        auto cover = CCLayerColor::create({0, 0, 0, 255}, screen.width, m_barHeight);
        m_bar->addChild(cover);
        auto blocker = CCMenu::create();
        blocker->setPosition({0.f, 0.f});
        blocker->setTouchPriority(BAR_TOUCH + 1);
        auto blank = CCNode::create();
        blank->setContentSize({screen.width, m_barHeight});
        auto wall = CCMenuItemSprite::create(blank, nullptr, nullptr, nullptr);
        wall->setPosition({middle, m_barHeight / 2.f});
        blocker->addChild(wall);
        m_bar->addChild(blocker);

        auto content = CCNode::create();
        content->setPosition({0.f, (m_barHeight - 62.f) / 2.f});
        m_bar->addChild(content, 1);
        box(content, "GJ_square01.png", {middle - 235.f, 1.f, 470.f, 60.f}, WHITE, 255, .6f);
        auto menu = menuIn(content, screen);
        menu->setTouchPriority(BAR_TOUCH);
        auto push = [&](CCNode* face, CCPoint at, auto callback) {
            auto item = CCMenuItemExt::createSpriteExtra(face, [callback](auto) mutable { callback(); });
            item->setPosition(at);
            menu->addChild(item);
        };
        auto text = [&](char const* name, char const* sprite, CCPoint at, float w, auto callback) {
            auto face = CCNode::create();
            face->setContentSize({w, 22.f});
            face->setAnchorPoint({.5f, .5f});
            box(face, sprite, {0.f, 0.f, w, 22.f}, WHITE, 255, .6f);
            label(face, name, "bigFont.fnt", {w / 2.f, 12.f}, .36f, WHITE, {.5f, .5f}, w - 10.f);
            push(face, at, callback);
        };
        // The bar replaces itself, so wait until the click is over
        auto redo = [this] {
            m_stale = true;
            Loader::get()->queueInMainThread([self = Ref(this)] { if (self->getParent()) self->rebuildBar(); });
        };
        auto check = [&](char const* name, float x, float w, bool& value) {
            push(icon(value ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png", 16.f), {x, 15.f}, [&value, redo] {
                value = !value;
                redo();
            });
            label(content, name, "bigFont.fnt", {x + 11.f, 15.5f}, .32f, WHITE, {0.f, .5f}, w);
        };

        label(content, "How many", "bigFont.fnt", {middle - 220.f, 41.5f}, .34f, WHITE, {0.f, .5f}, 66.f);
        auto change = [this, redo](int by) {
            m_count = std::clamp(m_count + by, 1, MOST);
            redo();
        };
        text("-10", "GJ_button_04.png", {middle - 134.f, 41.f}, 32.f, [change] { change(-10); });
        text("-", "GJ_button_04.png", {middle - 105.f, 41.f}, 22.f, [change] { change(-1); });
        label(content, std::to_string(m_count), "bigFont.fnt", {middle - 76.f, 41.5f}, .42f, PICKED, {.5f, .5f}, 34.f);
        text("+", "GJ_button_04.png", {middle - 47.f, 41.f}, 22.f, [change] { change(1); });
        text("+10", "GJ_button_04.png", {middle - 18.f, 41.f}, 32.f, [change] { change(10); });

        text("Undo point", "GJ_button_04.png", {middle + 46.f, 41.f}, 80.f, [this] {
            if (!m_points.empty()) m_points.pop_back();
            m_stale = true;
        });
        text("Cancel", "GJ_button_06.png", {middle + 121.f, 41.f}, 60.f, [this] { this->close(); });
        text("Place", "GJ_button_01.png", {middle + 190.f, 41.f}, 68.f, [this] { this->finish(); });

        check("Turn along", middle - 212.f, 74.f, m_turn);
        check("Curved", middle - 112.f, 56.f, m_smooth);
        check("Keep as one piece", middle - 32.f, 116.f, m_together);
        check("Keep originals", middle + 112.f, 92.f, m_keep);
    }

    void PathTool::finish() {
        auto ends = this->stops();
        if (ends.empty()) {
            Notification::create("Click at least two points in the level", NotificationIcon::Info)->show();
            return;
        }
        auto layer = m_editor->m_editorLayer;
        size_t total = ends.size() * (m_together ? m_objects.size() : 1);
        if (total > 20000) {
            Notification::create(fmt::format("That would be {} objects, try fewer", total), NotificationIcon::Warning)->show();
            return;
        }
        std::vector<place::Props> saved;
        for (auto const& object : m_objects) {
            auto props = place::parse(object->getSaveString(layer));
            props.erase(108); // copies shouldn't be linked to the originals
            saved.push_back(std::move(props));
        }
        std::vector<place::Pending> pending;
        CCPoint center {m_bounds.getMidX(), m_bounds.getMidY()};
        for (size_t i = 0; i < ends.size(); i++) {
            auto const& stop = ends[i];
            float angle = m_turn ? stop.angle : 0.f;
            auto add = [&](size_t which, CCPoint offset) {
                auto p = path::turned({offset.x, offset.y}, angle);
                pending.push_back({saved[which], CCPoint(stop.at.x + p.x, stop.at.y + p.y), -angle});
            };
            if (!m_together) add(i % m_objects.size(), {0.f, 0.f});
            else for (size_t n = 0; n < m_objects.size(); n++) add(n, m_objects[n]->getPosition() - center);
        }
        auto made = place::createAll(m_editor, pending);
        if (!made) {
            Notification::create(made.unwrapErr(), NotificationIcon::Error)->show();
            return;
        }
        Ref<CCArray> created = made.unwrap();
        if (!m_keep) {
            auto removed = CCArray::create();
            for (auto const& object : m_objects) {
                if (!layer->m_objects->containsObject(object)) continue;
                removed->addObject(object);
            }
            for (auto object : CCArrayExt<GameObject*>(removed)) {
                m_editor->deselectObject(object);
                layer->removeObject(object, true);
            }
            if (removed->count()) layer->addToUndoList(UndoObject::createWithArray(removed, UndoCommand::DeleteMulti), false);
        }
        m_editor->deselectAll();
        bool linked = m_editor->m_linkControlsDisabled;
        m_editor->m_linkControlsDisabled = true;
        auto picked = CCArray::create();
        picked->addObjectsFromArray(created);
        m_editor->selectObjects(picked, true);
        m_editor->m_linkControlsDisabled = linked;
        m_editor->updateButtons();
        m_editor->updateObjectInfoLabel();
        Notification::create(fmt::format("Placed {} objects", created->count()), NotificationIcon::Success)->show();
        this->close();
    }
}
