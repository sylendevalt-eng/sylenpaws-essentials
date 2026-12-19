#pragma once

#include "PathMath.hpp"
#include "Ui.hpp"

namespace sylen {
    // Click a curve in the level, and the selected objects are spread along it
    class PathTool : public cocos2d::CCLayer {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<geode::Ref<GameObject>> m_objects;
        cocos2d::CCRect m_bounds;
        std::vector<path::Point> m_points;
        int m_dragging = -1;

        float m_barHeight = 62.f;
        int m_count = 2;
        bool m_together = false; // the selection as one piece, instead of every object on its own
        bool m_turn = true;
        bool m_smooth = true;
        bool m_keep = false;
        bool m_stale = true;
        cocos2d::CCPoint m_drawnAt;
        float m_drawnScale = 0.f;

        cocos2d::CCDrawNode* m_draw = nullptr;
        cocos2d::CCNode* m_bar = nullptr;

        bool init(EditorUI* editor);
        cocos2d::CCPoint toScreen(path::Point point);
        path::Point toLevel(cocos2d::CCPoint point);
        std::vector<path::Stop> stops();
        void rebuildBar();
        void redraw();
        void finish();
        void close();

        void registerWithTouchDispatcher() override;
        bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchMoved(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchEnded(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void ccTouchCancelled(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override;
        void update(float dt) override;

    public:
        static void start(EditorUI* editor);
        static PathTool* get();
        ~PathTool() override;
    };
}
