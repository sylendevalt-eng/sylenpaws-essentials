#pragma once

#include <Geode/Geode.hpp>

namespace sylen {
    // Same for as long as the level exists, also when it's renamed
    std::string levelKey(GJGameLevel* level);

    // Lists the mod keeps per level in its own save file
    matjson::Value loadFor(GJGameLevel* level, char const* what);
    void saveFor(GJGameLevel* level, char const* what, matjson::Value list);

    struct Bookmark {
        std::string name;
        float x = 0.f;
        float y = 0.f;
        float zoom = 1.f;
    };

    // Saved camera spots. They live in the mod's own save file, never in the level.
    namespace bookmarks {
        std::vector<Bookmark> load(GJGameLevel* level); // sorted from left to right
        void save(GJGameLevel* level, std::vector<Bookmark> list);

        Bookmark here(EditorUI* editor, std::string name);
        std::string freeName(std::vector<Bookmark> const& list);
        void quickAdd(EditorUI* editor);
        void jump(EditorUI* editor, bool forward);
    }

    void moveCamera(EditorUI* editor, cocos2d::CCPoint center, float zoom);

    // How many objects the game would have on screen at each spot of the level
    struct Load {
        static constexpr float STEP = 100.f;

        std::vector<int> columns; // for a screen whose left edge is at index * STEP
        float length = 0.f;       // where the last object is
        int most = 0;
        cocos2d::CCPoint mostAt;  // the middle of the busiest screen

        static Load measure(LevelEditorLayer* layer);

        int at(float screenLeft) const;
        float heat(float screenLeft) const; // 0 to 1
    };

    cocos2d::ccColor4F heatColor(float heat);

    // Draws the lag map and the bookmarks on the position bar at the top of the editor
    class BarOverlay : public cocos2d::CCNode {
    protected:
        EditorUI* m_editor = nullptr;
        cocos2d::CCDrawNode* m_draw = nullptr;
        Load m_load;
        std::vector<Bookmark> m_bookmarks;
        cocos2d::CCPoint m_lastPosition;
        float m_lastScale = 0.f;
        float m_sinceMeasure = 0.f;
        bool m_stale = true;

        // Camera left edge -> place on the bar
        float m_start = 0.f;
        float m_perUnit = 0.f;
        float m_barLeft = 0.f;
        float m_barRight = 0.f;

        bool init(EditorUI* editor);
        float thumbX();
        bool learnBar();
        void tick(float dt);
        void redraw();

    public:
        static BarOverlay* create(EditorUI* editor);
        static BarOverlay* get();
        ~BarOverlay() override;

        static bool lagMapOn();
        void refresh(); // after a bookmark or the switch changed
    };
}
