#pragma once

#include "Structures.hpp"
#include "Ui.hpp"

namespace sylen {
    // Every structure in the level
    class StructuresPopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<Structure> m_list;
        std::set<int> m_ticked; // by group, so it survives changes to the list
        int m_page = 0;
        float m_length = 0.f;
        cocos2d::CCNode* m_content = nullptr;

        bool init(EditorUI* editor, float length);
        void rebuild();
        void makeNew();
        void syncAll();
        void remove(size_t index);

    public:
        static StructuresPopup* create(EditorUI* editor, float length);
    };

    // How one or more structures move
    class StructurePopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<Structure> m_list;
        std::vector<size_t> m_chosen; // which ones in the list
        motion::Settings m_settings; // of the tab that's open
        motion::Settings m_other;    // of the other tab
        bool m_goingOut = false;     // which tab is open
        bool m_leaves = false;
        Tempo m_tempo;
        float m_stagger = 0.f;
        int m_preset = 0;
        float m_lengthOfLevel = 0.f;
        cocos2d::CCNode* m_content = nullptr;
        cocos2d::CCLabelBMFont* m_summary = nullptr;

        bool init(EditorUI* editor, std::vector<int> const& groups, float length);
        std::vector<Structure> result(); // the chosen ones with the new settings
        void rebuild();
        void rebuildSoon();
        void fitTab();
        void openTab(bool goingOut);
        void showSummary();
        void apply();
        void preview();
        void reroll();
        void back();
        void store();

    public:
        static StructurePopup* create(EditorUI* editor, std::vector<int> const& groups, float length);
    };
}
