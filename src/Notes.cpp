#include "Notes.hpp"
#include "LevelMap.hpp"
#include "TriggerPreview.hpp"

#include <algorithm>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        NoteLayer* s_layer = nullptr;

        constexpr ccColor3B PAPER {255, 224, 96};
        constexpr ccColor3B PAPER_DONE {150, 200, 120};
        constexpr ccColor3B INK {40, 28, 0};
        constexpr float PIN = 16.f;
        constexpr int MAX_LETTERS = 90;

        CCNode* pinFace(bool done) {
            auto face = CCNode::create();
            face->setContentSize({PIN, PIN});
            face->setAnchorPoint({.5f, .5f});
            box(face, "square02b_small.png", {-1.f, -1.f, PIN + 2.f, PIN + 2.f}, {0, 0, 0}, 255, .5f);
            box(face, "square02b_small.png", {0.f, 0.f, PIN, PIN}, done ? PAPER_DONE : PAPER, 255, .5f);
            if (done) {
                auto tick = icon("GJ_completesIcon_001.png", 12.f);
                tick->setPosition({PIN / 2.f, PIN / 2.f});
                face->addChild(tick, 2);
            }
            else label(face, "!", "bigFont.fnt", {PIN / 2.f + .3f, PIN / 2.f + .8f}, .42f, WHITE, {.5f, .5f});
            return face;
        }
    }

    namespace notes {
        std::vector<Note> load(GJGameLevel* level) {
            std::vector<Note> list;
            for (auto const& item : loadFor(level, "notes")) {
                Note note;
                note.text = item["text"].asString().unwrapOr("");
                note.x = static_cast<float>(item["x"].asDouble().unwrapOr(0.0));
                note.y = static_cast<float>(item["y"].asDouble().unwrapOr(0.0));
                note.done = item["done"].asBool().unwrapOr(false);
                if (note.text.empty() || !std::isfinite(note.x) || !std::isfinite(note.y)) continue;
                list.push_back(std::move(note));
            }
            return list;
        }

        void save(GJGameLevel* level, std::vector<Note> const& list) {
            auto json = matjson::Value::array();
            for (auto const& note : list) {
                auto item = matjson::Value::object();
                item["text"] = note.text;
                item["x"] = note.x;
                item["y"] = note.y;
                item["done"] = note.done;
                json.push(item);
            }
            saveFor(level, "notes", std::move(json));
            if (s_layer) s_layer->rebuild();
        }

        bool shown() {
            return Mod::get()->getSavedValue<bool>("notes-shown", true);
        }

        void quickAdd(EditorUI* editor) {
            auto screen = CCRect {{0.f, 0.f}, CCDirector::get()->getWinSize()};
            auto at = getMousePos();
            if (!screen.containsPoint(at) || at.y < editor->m_toolbarHeight) at = screen.size / 2.f;
            auto place = editor->m_editorLayer->m_objectLayer->convertToNodeSpace(at);
            if (auto popup = NotePopup::create(editor, -1, {"", place.x, place.y})) popup->show();
        }
    }

    NoteLayer* NoteLayer::create(EditorUI* editor) {
        auto ret = new NoteLayer();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    NoteLayer* NoteLayer::get() {
        return s_layer;
    }

    NoteLayer::~NoteLayer() {
        if (s_layer == this) s_layer = nullptr;
    }

    bool NoteLayer::init(EditorUI* editor) {
        if (!CCNode::init()) return false;
        m_editor = editor;
        s_layer = this;
        this->setID("notes"_spr);

        m_papers = CCNode::create();
        this->addChild(m_papers);

        m_menu = CCMenu::create();
        m_menu->setPosition({0.f, 0.f});
        // Before the level itself, but after every button in the editor
        m_menu->setTouchPriority(-1);
        this->addChild(m_menu, 1);

        this->rebuild();
        this->scheduleUpdate();
        return true;
    }

    void NoteLayer::rebuild() {
        m_pins.clear();
        m_papers->removeAllChildren();
        m_menu->removeAllChildren();

        auto list = notes::load(m_editor->m_editorLayer->m_level);
        for (size_t i = 0; i < list.size(); i++) {
            auto const& note = list[i];

            constexpr float SCALE = .5f, WIDEST = 130.f;
            auto text = CCLabelBMFont::create(note.text.c_str(), "chatFont.fnt", WIDEST / SCALE, kCCTextAlignmentLeft);
            text->setScale(SCALE);
            text->setColor(INK);
            text->setAnchorPoint({0.f, 1.f});
            auto size = text->getScaledContentSize();
            float w = size.width + 12.f, h = std::max(size.height + 8.f, PIN);

            // The paper hangs from the pin
            auto paper = CCNode::create();
            GLubyte opacity = note.done ? 120 : 235;
            box(paper, "square02b_small.png", {0.f, -h, w, h}, note.done ? PAPER_DONE : PAPER, opacity, .5f);
            text->setOpacity(note.done ? 150 : 255);
            text->setPosition({6.f, -(h - size.height) / 2.f});
            paper->addChild(text, 2);
            m_papers->addChild(paper);

            auto button = CCMenuItemExt::createSpriteExtra(pinFace(note.done), [this, i, note](auto) {
                if (auto popup = NotePopup::create(m_editor, static_cast<int>(i), note)) popup->show();
            });
            m_menu->addChild(button);
            m_pins.push_back({{note.x, note.y}, button, paper});
        }
        this->update(0.f);
    }

    void NoteLayer::update(float) {
        auto preview = TriggerPreview::get();
        bool show = !m_pins.empty() && notes::shown() && !m_editor->m_uiHidden
            && m_editor->m_editorLayer->m_playbackMode == PlaybackMode::Not && !(preview && preview->isRunning());
        this->setVisible(show);
        // Hidden buttons of a hidden parent could still be clicked otherwise
        m_menu->setEnabled(show);
        if (!show) return;

        auto level = m_editor->m_editorLayer->m_objectLayer;
        auto screen = CCDirector::get()->getWinSize();
        // Far away there's no room for text, so only the pins stay
        bool readable = level->getScale() >= .35f;
        for (auto const& pin : m_pins) {
            auto at = this->convertToNodeSpace(level->convertToWorldSpace(pin.place));
            bool inView = at.x > -PIN && at.x < screen.width + PIN && at.y > m_editor->m_toolbarHeight + PIN / 2.f && at.y < screen.height + PIN;
            pin.button->setVisible(inView);
            pin.button->setPosition(at);
            pin.paper->setVisible(readable && at.x > -200.f && at.x < screen.width + PIN && at.y < screen.height + 100.f);
            pin.paper->setPosition(at + CCPoint(PIN / 2.f + 2.f, PIN / 2.f));
        }
    }

    NotePopup* NotePopup::create(EditorUI* editor, int index, Note note, geode::Function<void()> changed) {
        auto ret = new NotePopup();
        if (ret->init(editor, index, std::move(note), std::move(changed))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool NotePopup::init(EditorUI* editor, int index, Note note, geode::Function<void()> changed) {
        if (!Popup::init(330.f, 124.f)) return false;
        this->setID("note-popup"_spr);
        m_editor = editor;
        m_index = index;
        m_note = std::move(note);
        m_changed = std::move(changed);

        bool isNew = index < 0;
        label(m_mainLayer, isNew ? "New note" : "Edit note", "goldFont.fnt", {165.f, 104.f}, .7f, WHITE, {.5f, .5f});

        m_input = TextInput::create(298.f, "What to remember here", "chatFont.fnt");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(MAX_LETTERS);
        m_input->setAlignment(Label::Alignment::Left);
        m_input->setString(m_note.text);
        m_input->setPosition({165.f, 72.f});
        m_mainLayer->addChild(m_input, 3);

        auto push = [this](char const* text, char const* sprite, float x, float w, geode::Function<void()> callback) {
            auto face = plate(sprite, w, 26.f, .7f);
            label(face, text, "bigFont.fnt", {w / 2.f, 14.f}, .42f, WHITE, {.5f, .5f}, w - 12.f);
            button(m_mainLayer, face, {x, 28.f}, std::move(callback));
        };

        if (isNew) {
            push("Save", "GJ_button_01.png", 165.f, 90.f, [this] { this->saveText(); });
            return true;
        }
        push("Save", "GJ_button_01.png", 52.f, 68.f, [this] { this->saveText(); });
        push(m_note.done ? "Not done" : "Done", "GJ_button_02.png", 127.f, 72.f, [this] {
            this->finish([this](std::vector<Note>& list) { list[m_index].done = !list[m_index].done; });
        });
        push("Move here", "GJ_button_04.png", 206.f, 76.f, [this] {
            auto center = bookmarks::here(m_editor, "");
            this->finish([this, center](std::vector<Note>& list) {
                list[m_index].x = center.x;
                list[m_index].y = center.y;
            });
        });
        push("Delete", "GJ_button_06.png", 281.f, 64.f, [this] {
            this->finish([this](std::vector<Note>& list) { list.erase(list.begin() + m_index); });
        });
        return true;
    }

    void NotePopup::saveText() {
        auto text = std::string(string::trim(m_input->getString()));
        if (text.empty()) {
            Notification::create("Write something first", NotificationIcon::Warning)->show();
            return;
        }
        this->finish([this, text](std::vector<Note>& list) {
            if (m_index >= 0) {
                list[m_index].text = text;
                return;
            }
            list.push_back({text, m_note.x, m_note.y});
            // A new note nobody can see would be confusing
            Mod::get()->setSavedValue("notes-shown", true);
        });
    }

    void NotePopup::finish(geode::Function<void(std::vector<Note>&)> change) {
        this->closeThen([&] {
            auto level = m_editor->m_editorLayer->m_level;
            auto list = notes::load(level);
            if (m_index >= static_cast<int>(list.size())) return;
            change(list);
            notes::save(level, list);
            if (m_changed) m_changed();
        });
    }

    namespace {
        constexpr float LIST_W = 380.f, LIST_H = 250.f, EDGE = 14.f, ROW = 27.f;
        constexpr int PER_PAGE = 6;
    }

    NotesPopup* NotesPopup::create(EditorUI* editor, float length) {
        auto ret = new NotesPopup();
        if (ret->init(editor, length)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool NotesPopup::init(EditorUI* editor, float length) {
        if (!Popup::init(LIST_W, LIST_H)) return false;
        this->setID("notes-popup"_spr);
        m_editor = editor;
        m_length = length;
        label(m_mainLayer, "Notes", "goldFont.fnt", {30.f, 228.f}, .8f, WHITE);
        box(m_mainLayer, "square02b_001.png", {EDGE, 44.f, LIST_W - EDGE * 2.f, 168.f}, BROWN, 255);
        m_content = this->area();
        this->rebuild();
        return true;
    }

    void NotesPopup::rebuild() {
        m_content->removeAllChildren();
        auto level = m_editor->m_editorLayer->m_level;
        m_notes = notes::load(level);

        // What's left to do first, each part from left to right
        std::vector<int> order(m_notes.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = static_cast<int>(i);
        std::ranges::stable_sort(order, [this](int a, int b) {
            if (m_notes[a].done != m_notes[b].done) return !m_notes[a].done;
            return m_notes[a].x < m_notes[b].x;
        });

        auto left = std::ranges::count(m_notes, false, &Note::done);
        label(
            m_content, m_notes.empty() ? "" : left ? fmt::format("{} left to do", left) : "All done!", "bigFont.fnt",
            {104.f, 227.f}, .38f, left ? WHITE : PICKED
        );

        auto check = [this](bool on, CCPoint at, geode::Function<void()> callback) {
            button(m_content, icon(on ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png", 18.f), at, std::move(callback));
        };
        check(notes::shown(), {262.f, 228.f}, [this] {
            Mod::get()->setSavedValue("notes-shown", !notes::shown());
            later(this, [](NotesPopup* self) { self->rebuild(); });
        });
        label(m_content, "Show in level", "bigFont.fnt", {275.f, 229.f}, .34f, WHITE, {0.f, .5f}, 90.f);

        int total = static_cast<int>(order.size());
        int pages = std::max(1, (total + PER_PAGE - 1) / PER_PAGE);
        m_page = std::clamp(m_page, 0, pages - 1);
        if (!total) {
            label(
                m_content, "Leave yourself notes in the level, like \"fix this jump\".", "chatFont.fnt",
                {LIST_W / 2.f, 128.f}, .7f, WHITE, {.5f, .5f}, LIST_W - 60.f
            );
        }

        for (int slot = 0; slot < PER_PAGE && m_page * PER_PAGE + slot < total; slot++) {
            int index = order[m_page * PER_PAGE + slot];
            auto const& note = m_notes[index];
            float y = 195.f - slot * ROW;

            check(note.done, {EDGE + 15.f, y}, [this, index] {
                if (index < static_cast<int>(m_notes.size())) m_notes[index].done = !m_notes[index].done;
                notes::save(m_editor->m_editorLayer->m_level, m_notes);
                later(this, [](NotesPopup* self) { self->rebuild(); });
            });

            constexpr float WIDE = 290.f;
            auto face = plate(note.done ? "GJ_button_05.png" : "GJ_button_04.png", WIDE, 23.f);
            auto text = label(face, note.text, "chatFont.fnt", {9.f, 12.f}, .62f, WHITE);
            // Long notes end in dots instead of shrinking until nobody can read them
            auto letters = note.text;
            while (text->getScaledContentWidth() > WIDE - 50.f && letters.size() > 1) {
                // Some letters are made of several bytes, so drop all of them together
                while (letters.size() > 1 && (letters.back() & 0xC0) == 0x80) letters.pop_back();
                letters.pop_back();
                text->setString((letters + "...").c_str());
            }
            if (note.done) text->setOpacity(140);
            label(
                face, fmt::format("{}%", percentOf(note.x, m_length)), "bigFont.fnt", {WIDE - 7.f, 12.5f}, .28f, PICKED,
                {1.f, .5f}
            );
            button(m_content, face, {EDGE + 28.f + WIDE / 2.f, y}, [this, note] {
                auto editor = m_editor;
                this->closeThen([&] {
                    moveCamera(editor, {note.x, note.y}, std::max(editor->m_editorLayer->m_objectLayer->getScale(), .5f));
                });
            });
            button(m_content, icon("GJ_chatBtn_001.png", 18.f), {LIST_W - EDGE - 16.f, y}, [this, index, note] {
                auto popup = NotePopup::create(m_editor, index, note, [self = Ref(this)] { self->rebuild(); });
                if (popup) popup->show();
            });
        }

        this->pageArrows(m_content, 128.f, pages, [this, pages](int by) {
            later(this, [pages, by](NotesPopup* self) {
                self->m_page = (self->m_page + by + pages) % pages;
                self->rebuild();
            });
        });

        auto face = plate("GJ_button_01.png", 170.f, 24.f);
        label(face, "Add note here", "bigFont.fnt", {85.f, 13.f}, .42f, WHITE, {.5f, .5f});
        button(m_content, face, {LIST_W / 2.f, 26.f}, [this] {
            auto center = bookmarks::here(m_editor, "");
            auto popup = NotePopup::create(m_editor, -1, {"", center.x, center.y}, [self = Ref(this)] { self->rebuild(); });
            if (popup) popup->show();
        });
    }
}
