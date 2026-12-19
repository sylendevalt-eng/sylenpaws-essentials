#pragma once

#include "MirrorMath.hpp"
#include "Ui.hpp"

#include <unordered_map>
#include <unordered_set>

namespace sylen {
    // Symmetry mode: what happens on one side of a line also happens on the other.
    // Rather than copying every way to move or turn something, it looks at what changed since the
    // last frame. That way undo and tools from other mods work too.
    class Symmetry : public cocos2d::CCNode {
    protected:
        struct Pair {
            geode::Ref<GameObject> a, b;
            mirror::Pose poseA, poseB;
            bool hereA = true, hereB = true;       // in the level right now
            bool wasHereA = true, wasHereB = true; // the last time we looked
        };

        EditorUI* m_editor = nullptr;
        cocos2d::CCDrawNode* m_draw = nullptr;
        bool m_on = false;
        bool m_busy = false; // what happens now is our own doing
        mirror::Axis m_axis;

        std::unordered_map<int, Pair> m_pairs;
        std::unordered_map<GameObject*, int> m_pairOf;
        int m_nextPair = 0;
        std::vector<geode::Ref<GameObject>> m_added;
        std::unordered_set<GameObject*> m_fresh; // came in since the last frame
        size_t m_selectionMark = 0;

        // Where everything is, made when needed and thrown away after the frame
        std::unordered_multimap<uint64_t, GameObject*> m_places;
        bool m_placesKnown = false;

        bool init(EditorUI* editor);
        static mirror::Pose poseOf(GameObject* object);
        static bool counts(GameObject* object);
        static uint64_t placeKey(int id, float x, float y);
        void givePose(GameObject* object, mirror::Pose const& pose);
        GameObject* findTwin(GameObject* object);
        GameObject* makeTwin(GameObject* object);
        void pairUp(GameObject* a, GameObject* b);
        void forget(int pair);
        void lookAtSelection();
        void addTwins();
        void sync();
        void dropChanged();
        void drawLine();

    public:
        static Symmetry* create(EditorUI* editor);
        static Symmetry* get();
        ~Symmetry() override;

        bool isOn() const { return m_on; }
        mirror::Axis axis() const { return m_axis; }
        void setOn(bool on);
        void setAxis(mirror::Axis axis);

        // Called by the hooks in main.cpp
        void placed(GameObject* object);
        void cameIn(GameObject* object);
        void wentAway(GameObject* object);
        void beforeUndo();
        void afterUndo();

        void update(float dt) override;
    };

    class SymmetryPopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        cocos2d::CCNode* m_content = nullptr;
        bool init(EditorUI* editor);
        void rebuild();

    public:
        static SymmetryPopup* create(EditorUI* editor);
    };
}
