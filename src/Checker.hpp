#pragma once

#include "CheckRules.hpp"
#include "Ui.hpp"

namespace sylen {
    // Lists likely mistakes in the level. It only looks: clicking one selects it, nothing more.
    class CheckerPopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<geode::Ref<GameObject>> m_objects;
        std::vector<check::Problem> m_problems;
        float m_length = 0.f;
        cocos2d::CCNode* m_content = nullptr;

        bool init(EditorUI* editor, float length);
        void look();
        void rebuild();
        void select(std::vector<size_t> const& which, bool onlyExtras);

    public:
        static CheckerPopup* create(EditorUI* editor, float length);
    };
}
