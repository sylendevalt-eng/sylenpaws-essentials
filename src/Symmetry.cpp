#include "Symmetry.hpp"
#include "LevelMap.hpp"
#include "PlaceTools.hpp"
#include "Placer.hpp"
#include "Structures.hpp"

#include <cmath>
#include <algorithm>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        Symmetry* s_symmetry = nullptr;
    }

    Symmetry* Symmetry::create(EditorUI* editor) {
        auto ret = new Symmetry();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    Symmetry* Symmetry::get() {
        return s_symmetry;
    }

    Symmetry::~Symmetry() {
        if (s_symmetry == this) s_symmetry = nullptr;
    }

    bool Symmetry::init(EditorUI* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        s_symmetry = this;
        this->setID("symmetry"_spr);
        m_draw = CCDrawNode::create();
        this->addChild(m_draw);
        this->scheduleUpdate();
        return true;
    }

    mirror::Pose Symmetry::poseOf(GameObject* object) {
        auto at = object->getPosition();
        return {
            at.x, at.y, object->getRotationX(), object->getRotationY(), object->m_scaleX, object->m_scaleY,
            object->isFlipX(), object->isFlipY()
        };
    }

    // Triggers would run twice, and there's only one start.
    // 1816 is the middle of a moving structure.
    bool Symmetry::counts(GameObject* object) {
        return object && !object->isTrigger() && object->m_objectID != 31 && object->m_objectID != 1816;
    }

    void Symmetry::givePose(GameObject* object, mirror::Pose const& pose) {
        auto now = poseOf(object);
        if (!mirror::sameTurn(now.turnX, pose.turnX)) object->setRotationX(pose.turnX);
        if (!mirror::sameTurn(now.turnY, pose.turnY)) object->setRotationY(pose.turnY);
        if (now.flipX != pose.flipX) object->setFlipX(pose.flipX);
        if (now.flipY != pose.flipY) object->setFlipY(pose.flipY);
        if (std::abs(now.sizeX - pose.sizeX) > .0005f) object->updateCustomScaleX(pose.sizeX);
        if (std::abs(now.sizeY - pose.sizeY) > .0005f) object->updateCustomScaleY(pose.sizeY);
        // Also puts it in the right part of the level for drawing and hitboxes
        m_editor->moveObject(object, {pose.x - now.x, pose.y - now.y});
        object->updateStartPos();
    }

    uint64_t Symmetry::placeKey(int id, float x, float y) {
        auto part = [](float v) { return static_cast<uint64_t>(static_cast<int64_t>(std::lround(v)) & 0xffffff); };
        return static_cast<uint64_t>(id & 0xffff) << 48 | part(x) << 24 | part(y);
    }

    GameObject* Symmetry::findTwin(GameObject* object) {
        if (!m_placesKnown) {
            m_placesKnown = true;
            m_places.clear();
            auto objects = m_editor->m_editorLayer->m_objects;
            m_places.reserve(objects->count());
            for (auto other : CCArrayExt<GameObject*>(objects)) {
                if (!counts(other)) continue;
                auto at = other->getPosition();
                if (std::isfinite(at.x) && std::isfinite(at.y)) m_places.emplace(placeKey(other->m_objectID, at.x, at.y), other);
            }
        }
        auto wanted = mirror::flipped(poseOf(object), m_axis);
        GameObject* close = nullptr;
        // A spot can be rounded either way
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                auto [from, to] = m_places.equal_range(placeKey(object->m_objectID, wanted.x + dx, wanted.y + dy));
                for (; from != to; ++from) {
                    auto other = from->second;
                    if (other == object || m_pairOf.contains(other)) continue;
                    auto pose = poseOf(other);
                    if (mirror::same(pose, wanted)) return other;
                    if (mirror::looksLike(pose, wanted)) close = other;
                }
            }
        }
        return close;
    }

    GameObject* Symmetry::makeTwin(GameObject* object) {
        auto layer = m_editor->m_editorLayer;
        auto props = place::parse(object->getSaveString(layer));
        props.erase(108); // linked to others
        props.erase(274); // group parent, there can only be one
        auto made = layer->createObjectsFromString(place::write(props), true, true);
        if (!made || !made->count()) return nullptr;
        auto twin = static_cast<GameObject*>(made->objectAtIndex(0));
        this->givePose(twin, mirror::flipped(poseOf(object), m_axis));
        return twin;
    }

    void Symmetry::pairUp(GameObject* a, GameObject* b) {
        int id = m_nextPair++;
        m_pairs[id] = {a, b, poseOf(a), poseOf(b)};
        m_pairOf[a] = id;
        m_pairOf[b] = id;
    }

    void Symmetry::forget(int id) {
        auto found = m_pairs.find(id);
        if (found == m_pairs.end()) return;
        m_pairOf.erase(found->second.a);
        m_pairOf.erase(found->second.b);
        m_pairs.erase(found);
    }

    void Symmetry::setOn(bool on) {
        if (m_on == on) return;
        m_on = on;
        m_selectionMark = 0;
        m_added.clear();
        // Things may have changed while it was off
        if (on) this->dropChanged();
    }

    void Symmetry::setAxis(mirror::Axis axis) {
        if (m_axis == axis) return;
        m_axis = axis;
        m_pairs.clear();
        m_pairOf.clear();
        m_selectionMark = 0;
    }

    void Symmetry::placed(GameObject* object) {
        if (m_on && !m_busy && counts(object)) m_added.push_back(object);
    }

    void Symmetry::cameIn(GameObject* object) {
        m_placesKnown = false;
        if (m_busy) return;
        m_fresh.insert(object);
        if (auto found = m_pairOf.find(object); found != m_pairOf.end()) {
            auto& pair = m_pairs[found->second];
            (pair.a == object ? pair.hereA : pair.hereB) = true;
        }
    }

    void Symmetry::wentAway(GameObject* object) {
        if (m_busy) return;
        // Deleting without selecting first: look for the other side right now.
        // The game also makes objects only to draw a button with them, and removes those right away.
        if (m_on && !m_fresh.contains(object) && !m_pairOf.contains(object) && counts(object)) {
            if (!mirror::onLine(poseOf(object), m_axis)) {
                if (auto twin = this->findTwin(object)) this->pairUp(object, twin);
            }
        }
        if (m_placesKnown) {
            auto at = object->getPosition();
            auto [from, to] = m_places.equal_range(placeKey(object->m_objectID, at.x, at.y));
            for (; from != to; ++from) {
                if (from->second != object) continue;
                m_places.erase(from);
                break;
            }
        }
        if (auto found = m_pairOf.find(object); found != m_pairOf.end()) {
            auto& pair = m_pairs[found->second];
            (pair.a == object ? pair.hereA : pair.hereB) = false;
        }
    }

    void Symmetry::beforeUndo() {
        if (m_on && !m_pairs.empty()) this->sync();
        this->dropChanged();
    }

    // Lets go of pairs where one side changed while symmetry was off
    void Symmetry::dropChanged() {
        std::vector<int> broken;
        for (auto& [id, pair] : m_pairs) {
            auto a = poseOf(pair.a), b = poseOf(pair.b);
            if (pair.hereA != pair.hereB || mirror::whatChanged(pair.poseA, a, pair.poseB, b) != mirror::Change::None) broken.push_back(id);
        }
        for (int id : broken) this->forget(id);
    }

    void Symmetry::afterUndo() {
        if (!m_pairs.empty()) this->sync();
    }

    void Symmetry::sync() {
        auto layer = m_editor->m_editorLayer;
        m_busy = true;
        std::vector<int> broken;
        bool counted = false;
        for (auto& [id, pair] : m_pairs) {
            // One side was deleted, or brought back by undo
            bool changedA = pair.hereA != pair.wasHereA, changedB = pair.hereB != pair.wasHereB;
            if (changedA != changedB) {
                bool here = changedA ? pair.hereA : pair.hereB;
                GameObject* other = changedA ? pair.b : pair.a;
                bool& otherHere = changedA ? pair.hereB : pair.hereA;
                if (otherHere != here) {
                    if (here) {
                        layer->addToSection(other);
                        layer->addSpecial(other);
                    }
                    else {
                        m_editor->deselectObject(other);
                        layer->removeObject(other, true);
                    }
                    otherHere = here;
                    counted = true;
                }
            }
            pair.wasHereA = pair.hereA;
            pair.wasHereB = pair.hereB;
            if (!pair.hereA || !pair.hereB) continue;

            auto a = poseOf(pair.a), b = poseOf(pair.b);
            switch (mirror::whatChanged(pair.poseA, a, pair.poseB, b)) {
                case mirror::Change::None: continue;
                case mirror::Change::First: this->givePose(pair.b, mirror::follow(pair.poseA, a, b, m_axis)); break;
                case mirror::Change::Second: this->givePose(pair.a, mirror::follow(pair.poseB, b, a, m_axis)); break;
                case mirror::Change::Both: {
                    // Both selected and moved together. If they no longer mirror each other, let go.
                    auto wanted = mirror::follow(pair.poseA, a, pair.poseB, m_axis);
                    if (!mirror::same(wanted, b)) broken.push_back(id);
                    break;
                }
            }
            pair.poseA = poseOf(pair.a);
            pair.poseB = poseOf(pair.b);
        }
        for (int id : broken) this->forget(id);
        if (counted) m_editor->updateObjectInfoLabel();
        m_busy = false;
    }

    void Symmetry::addTwins() {
        if (m_added.empty()) return;
        auto added = std::move(m_added);
        m_added.clear();
        // Something pasted can already have both sides in it
        m_placesKnown = false;
        m_busy = true;
        for (auto const& object : added) {
            if (m_pairOf.contains(object) || !m_editor->m_editorLayer->m_objects->containsObject(object)) continue;
            if (mirror::onLine(poseOf(object), m_axis)) continue;
            if (auto twin = this->findTwin(object)) {
                this->pairUp(object, twin);
                continue;
            }
            if (auto twin = this->makeTwin(object)) this->pairUp(object, twin);
        }
        m_busy = false;
        m_placesKnown = false;
        m_editor->updateObjectInfoLabel();
    }

    // What you select is what you're about to change, so find its other side now
    void Symmetry::lookAtSelection() {
        Ref<CCArray> selection = selectedObjects(m_editor);
        size_t mark = selection->count();
        for (auto object : CCArrayExt<CCObject*>(selection)) mark = mark * 1000003 ^ std::hash<void*> {}(object);
        if (mark == m_selectionMark) return;
        m_selectionMark = mark;
        for (auto object : CCArrayExt<GameObject*>(selection)) {
            if (!counts(object) || m_pairOf.contains(object) || mirror::onLine(poseOf(object), m_axis)) continue;
            if (auto twin = this->findTwin(object)) this->pairUp(object, twin);
        }
    }

    void Symmetry::update(float) {
        bool idle = m_editor->m_editorLayer->m_playbackMode == PlaybackMode::Not;
        this->setVisible(m_on && idle && !m_editor->m_uiHidden);
        if (m_on && idle) {
            this->addTwins();
            this->sync();
            this->lookAtSelection();
            this->drawLine();
        }
        m_fresh.clear();
        m_placesKnown = false;
        if (!m_places.empty()) m_places.clear();
    }

    void Symmetry::drawLine() {
        m_draw->clear();
        auto objects = m_editor->m_editorLayer->m_objectLayer;
        auto at = [&](float along) {
            auto point = m_axis.upDown ? ccp(along, m_axis.at) : ccp(m_axis.at, along);
            return this->convertToNodeSpace(objects->convertToWorldSpace(point));
        };
        auto middle = objects->convertToNodeSpace(CCDirector::get()->getWinSize() / 2.f);
        float reach = 900.f / std::max(objects->getScale(), .05f), center = m_axis.upDown ? middle.x : middle.y;
        m_draw->drawSegment(at(center - reach), at(center + reach), .8f, {1.f, .35f, .9f, .75f});
    }

    SymmetryPopup* SymmetryPopup::create(EditorUI* editor) {
        auto ret = new SymmetryPopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool SymmetryPopup::init(EditorUI* editor) {
        if (!Symmetry::get() || !Popup::init(300.f, 186.f)) return false;
        this->setID("symmetry-popup"_spr);
        m_editor = editor;
        label(m_mainLayer, "Symmetry", "goldFont.fnt", {150.f, 164.f}, .8f, WHITE, {.5f, .5f});
        box(m_mainLayer, "square02b_001.png", {14.f, 58.f, 272.f, 88.f}, BROWN, 255);
        label(
            m_mainLayer, "Placing, moving, turning and deleting also happens on the other side. Triggers don't count.",
            "chatFont.fnt", {150.f, 19.f}, .5f, WHITE, {.5f, .5f}, 270.f
        );
        m_content = this->area();
        this->rebuild();
        return true;
    }

    void SymmetryPopup::rebuild() {
        m_content->removeAllChildren();
        auto symmetry = Symmetry::get();
        auto axis = symmetry->axis();
        auto redo = [this] { later(this, [](SymmetryPopup* self) { self->rebuild(); }); };

        stepper(m_content, {150.f, 130.f}, 190.f, axis.upDown ? "Up and down" : "Left and right", [this, axis, redo](int) {
            auto middle = bookmarks::here(m_editor, "");
            Symmetry::get()->setAxis({!axis.upDown, std::round((axis.upDown ? middle.x : middle.y) / 15.f) * 15.f});
            redo();
        });
        label(m_content, "Put the line in the middle of", "chatFont.fnt", {150.f, 109.f}, .6f, WHITE, {.5f, .5f});
        auto put = [this, axis, redo](CCPoint at) {
            Symmetry::get()->setAxis({axis.upDown, axis.upDown ? at.y : at.x});
            redo();
        };
        textButton(m_content, "The screen", "GJ_button_04.png", {84.f, 82.f}, 124.f, 26.f, [this, put] {
            auto middle = bookmarks::here(m_editor, "");
            // On the grid, or halfway a block
            put({std::round(middle.x / 15.f) * 15.f, std::round(middle.y / 15.f) * 15.f});
        });
        textButton(m_content, "The selection", "GJ_button_04.png", {216.f, 82.f}, 124.f, 26.f, [this, put] {
            Ref<CCArray> selection = selectedObjects(m_editor);
            std::vector<GameObject*> objects;
            for (auto object : CCArrayExt<GameObject*>(selection)) objects.push_back(object);
            if (objects.empty()) {
                Notification::create("Select something first", NotificationIcon::Warning)->show();
                return;
            }
            auto bounds = structures::boundsOf(objects);
            put({bounds.getMidX(), bounds.getMidY()});
        });
        bool on = symmetry->isOn();
        textButton(m_content, on ? "Turn off" : "Turn on", on ? "GJ_button_06.png" : "GJ_button_01.png", {150.f, 40.f}, 120.f, 28.f, [this, on, axis] {
            auto symmetry = Symmetry::get();
            // Never placed yet, so use where you are
            if (!on && axis.at == 0.f) {
                auto middle = bookmarks::here(m_editor, "");
                symmetry->setAxis({axis.upDown, std::round((axis.upDown ? middle.y : middle.x) / 15.f) * 15.f});
            }
            symmetry->setOn(!on);
            Notification::create(on ? "Symmetry off" : "Symmetry on", NotificationIcon::None, 1.f)->show();
            this->closeThen([] {});
        });
    }
}
