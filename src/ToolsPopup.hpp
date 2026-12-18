#pragma once

#include "LevelMap.hpp"

namespace sylen {
    // The window behind the mod's button: every tool, and a map of the level
    class ToolsPopup : public geode::Popup {
    protected:
        EditorUI* m_editor = nullptr;
        Load m_load;
        std::vector<Bookmark> m_bookmarks;
        int m_page = 0;

        cocos2d::CCNode* m_pads = nullptr;
        cocos2d::CCNode* m_list = nullptr;
        cocos2d::CCDrawNode* m_map = nullptr;

        bool init(EditorUI* editor);

        void rebuildPads();
        void rebuildList();
        void redrawMap();
        void goTo(cocos2d::CCPoint center, float zoom);
        void clickMap();

        void addBookmark();
        void rename(size_t index);
        void remove(size_t index);
        void changed();
        void later(geode::Function<void(ToolsPopup*)> action);

        CCMenuItemSpriteExtra* button(
            cocos2d::CCNode* parent, cocos2d::CCNode* face, cocos2d::CCPoint center, geode::Function<void()> callback
        );

    public:
        static ToolsPopup* create(EditorUI* editor);
    };
}
