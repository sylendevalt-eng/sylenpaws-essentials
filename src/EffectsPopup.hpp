#pragma once

#include "Placer.hpp"

namespace sylen {
    class EffectsPopup : public geode::Popup {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<UserPreset> m_mine;
        Timing m_timing;

        int m_selected = 0; // built-ins first, then the user's own
        int m_page = 0;
        Values m_values;

        cocos2d::CCDrawNode* m_timeline = nullptr;
        cocos2d::CCNode* m_timelineText = nullptr;
        cocos2d::CCNode* m_paramArea = nullptr;
        cocos2d::CCNode* m_padArea = nullptr;
        cocos2d::CCLabelBMFont* m_name = nullptr;
        cocos2d::CCLabelBMFont* m_hint = nullptr;

        bool init(EditorUI* editor);

        int padCount() const;
        bool isMine(int index) const;
        std::vector<Param> const& params() const;
        BuiltIn const* builtIn() const;

        void select(int index);
        void rebuildPads();
        void rebuildParams();
        void redrawTimeline();
        void rememberValues();
        void saveTiming();

        void place();
        void saveSelection();
        void saveTweaked();
        void renameMine();
        void deleteMine();
        void askName(std::string title, std::string start, geode::Function<void(std::string)> done);

        CCMenuItemSpriteExtra* addButton(
            cocos2d::CCNode* parent, cocos2d::CCNode* face, cocos2d::CCPoint center, geode::Function<void()> callback
        );
        CCMenuItemSpriteExtra* textButton(
            cocos2d::CCNode* parent, char const* text, cocos2d::CCRect box,
            char const* sprite, geode::Function<void()> callback
        );

    public:
        static EffectsPopup* create(EditorUI* editor);
    };
}
