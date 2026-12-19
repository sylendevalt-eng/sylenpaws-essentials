#pragma once

#include "CascadeMath.hpp"
#include "Structures.hpp"
#include "Ui.hpp"

namespace sylen {
    // The same movement or fade for many pieces, one after the other
    struct Cascade {
        int tag = 0;              // everything the mod placed for it
        std::vector<int> groups;  // one per piece
        std::vector<int> centers; // only when something turns or grows
        uint32_t seed = 1;

        cascade::Split split = cascade::Split::Columns;
        float wide = 1.f; // blocks
        cascade::Order order = cascade::Order::Right;
        enum class Next { Beats, Bars, Seconds, Enters } next = Next::Beats;
        float step = .25f;
        enum class Fade { None, In, Out } fade = Fade::In;
        motion::Settings motion;
    };

    namespace cascades {
        std::vector<Cascade> load(GJGameLevel* level);
        void save(GJGameLevel* level, std::vector<Cascade> const& list);
    }

    class CascadePopup : public ui::Window {
    protected:
        struct Piece {
            std::vector<GameObject*> objects;
            cocos2d::CCRect bounds;
            int steps = 0;
        };

        EditorUI* m_editor = nullptr;
        std::vector<Cascade> m_list;
        int m_index = -1; // which one is being changed, -1 for a new one
        Cascade m_cascade;
        std::vector<GameObject*> m_objects;
        std::vector<GameObject*> m_selected;
        std::vector<int> m_leaving; // groups of another cascade these objects come from
        Tempo m_tempo;
        cocos2d::CCNode* m_content = nullptr;
        cocos2d::CCLabelBMFont* m_summary = nullptr;

        bool init(EditorUI* editor);
        std::vector<Piece> pieces();
        // Problems with the settings, or nothing
        std::string problem(std::vector<Piece> const& pieces);
        double waitOf(Piece const& piece, float left, place::Timeline const& line);
        void startNew();
        void rebuild();
        void rebuildSoon();
        void showSummary();
        void preview();
        void apply();
        void remove();

    public:
        static CascadePopup* create(EditorUI* editor);
    };
}
