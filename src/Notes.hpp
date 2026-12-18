#pragma once

#include "Ui.hpp"

namespace sylen {
    struct Note {
        std::string text;
        float x = 0.f;
        float y = 0.f;
        bool done = false;
    };

    // Sticky notes. Like bookmarks, they live in the mod's save file and never in the level.
    namespace notes {
        std::vector<Note> load(GJGameLevel* level);
        void save(GJGameLevel* level, std::vector<Note> const& list);
        bool shown();

        // Opens the window for a new note under the mouse, or in the middle of the screen
        void quickAdd(EditorUI* editor);
    }

    // Draws the notes over the level, under the editor's buttons
    class NoteLayer : public cocos2d::CCNode {
    protected:
        struct Pin {
            cocos2d::CCPoint place;
            CCMenuItemSpriteExtra* button;
            cocos2d::CCNode* paper;
        };

        EditorUI* m_editor = nullptr;
        cocos2d::CCNode* m_papers = nullptr;
        cocos2d::CCMenu* m_menu = nullptr;
        std::vector<Pin> m_pins;

        bool init(EditorUI* editor);

    public:
        static NoteLayer* create(EditorUI* editor);
        static NoteLayer* get();
        ~NoteLayer() override;

        void rebuild();
        void update(float dt) override;
    };

    // Writes a new note or changes an existing one
    class NotePopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        int m_index = -1;
        Note m_note;
        geode::TextInput* m_input = nullptr;
        geode::Function<void()> m_changed;

        bool init(EditorUI* editor, int index, Note note, geode::Function<void()> changed);
        void finish(geode::Function<void(std::vector<Note>&)> change);
        void saveText();

    public:
        // Leave the index at -1 for a new note
        static NotePopup* create(EditorUI* editor, int index, Note note, geode::Function<void()> changed = nullptr);
    };

    // Every note in the level as a to-do list
    class NotesPopup : public ui::Window {
    protected:
        EditorUI* m_editor = nullptr;
        std::vector<Note> m_notes;
        float m_length = 0.f;
        int m_page = 0;
        cocos2d::CCNode* m_content = nullptr;

        bool init(EditorUI* editor, float length);
        void rebuild();

    public:
        static NotesPopup* create(EditorUI* editor, float length);
    };
}
