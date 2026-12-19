#include "Checker.hpp"
#include "LevelMap.hpp"

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        constexpr float W = 420.f, H = 250.f, EDGE = 14.f, TABS = 122.f, ROW = 25.f;
        constexpr int PER_PAGE = 6;

        struct Tab { char const* name; char const* about; };
        constexpr Tab TABS_TEXT[check::KINDS] {
            {"Empty groups", "These triggers point at a group with nothing in it."},
            {"Never runs", "Set to spawn, but without a group nothing can spawn them."},
            {"Clashes", "Different triggers change the same thing at the same spot."},
            {"Endless loops", "These spawn each other forever, which can freeze the game."},
            {"Stacked", "Identical in every way, same spot. Clicking selects the extras."},
        };

        // Where you were, so you can work through a list
        int s_tab = 0;
        int s_page = 0;
        std::string s_level;
    }

    CheckerPopup* CheckerPopup::create(EditorUI* editor, float length) {
        auto ret = new CheckerPopup();
        if (ret->init(editor, length)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool CheckerPopup::init(EditorUI* editor, float length) {
        if (!Popup::init(W, H)) return false;
        this->setID("checker-popup"_spr);
        m_editor = editor;
        m_length = length;
        this->look();

        auto key = levelKey(editor->m_editorLayer->m_level);
        if (key != s_level) {
            s_level = key;
            s_page = 0;
            // Start at the first list with something in it
            s_tab = m_problems.empty() ? 0 : static_cast<int>(m_problems.front().kind);
        }

        label(m_mainLayer, "Level checker", "goldFont.fnt", {30.f, 228.f}, .8f, WHITE);
        auto total = m_problems.size();
        label(
            m_mainLayer, total ? fmt::format("{} to look at", total) : "Nothing found!", "bigFont.fnt", {W - EDGE - 4.f, 227.f},
            .4f, total ? WHITE : PICKED, {1.f, .5f}, 150.f
        );
        box(m_mainLayer, "square02b_001.png", {EDGE + TABS, EDGE, W - EDGE * 2.f - TABS, 198.f}, BROWN, 255);
        m_content = this->area();
        this->rebuild();
        return true;
    }

    void CheckerPopup::look() {
        auto layer = m_editor->m_editorLayer;
        std::vector<check::Item> items;
        items.reserve(layer->m_objects->count());
        m_objects.reserve(layer->m_objects->count());

        for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) {
            check::Item item;
            item.id = object->m_objectID;
            auto position = object->getPosition();
            item.x = position.x;
            item.y = position.y;
            if (object->m_groups) {
                for (int i = 0; i < object->m_groupCount; i++) item.groups.push_back((*object->m_groups)[i]);
            }
            if (object->isTrigger()) {
                if (auto trigger = typeinfo_cast<EffectGameObject*>(object)) {
                    item.trigger = true;
                    item.spawned = trigger->m_isSpawnTriggered;
                    item.touched = trigger->m_isTouchTriggered;
                    item.multi = trigger->m_isMultiTriggered;

                    check::Raw raw;
                    raw.target = trigger->m_targetGroupID;
                    raw.center = trigger->m_centerGroupID;
                    raw.pulseGroup = trigger->m_pulseTargetType == 1;
                    raw.byControl = trigger->m_targetControlID;
                    raw.followsPlayer = trigger->m_targetPlayer1 || trigger->m_targetPlayer2 || trigger->m_followCPP;
                    if (item.id == 899) raw.color = trigger->getTargetColorIndex();
                    if (auto spawn = typeinfo_cast<SpawnTriggerGameObject*>(object)) {
                        raw.spawnDelay = spawn->m_spawnDelay;
                        raw.delayRange = spawn->m_delayRange;
                        for (auto const& swap : spawn->m_remapObjects) {
                            raw.remap.push_back(swap.m_groupID);
                            raw.remap.push_back(swap.m_chance);
                        }
                    }
                    if (auto random = typeinfo_cast<ChanceTriggerGameObject*>(object)) {
                        for (auto const& chance : random->m_chanceObjects) raw.chances.push_back(chance.m_groupID);
                    }
                    check::fill(item, raw);
                }
            }
            items.push_back(std::move(item));
            m_objects.push_back(object);
        }

        m_problems = check::run(items, [&](size_t i) {
            auto object = m_objects[i];
            auto text = std::string(object->getSaveString(layer));
            // What's saved is rounded, and doesn't have to be what you see. So copies also have to
            // be exactly the same size on the screen. Objects that pulse to music change all the time.
            auto look = [&](int key, float value) { text += fmt::format(",{},{:.9g}", key, value); };
            look(100001, object->m_scaleX);
            look(100002, object->m_scaleY);
            if (!object->m_usesAudioScale) {
                look(100003, object->getScaleX());
                look(100004, object->getScaleY());
            }
            look(100005, object->getRotationX());
            look(100006, object->getRotationY());
            return text;
        });
    }

    void CheckerPopup::select(std::vector<size_t> const& which, bool onlyExtras) {
        auto editor = m_editor;
        auto picked = CCArray::create();
        for (size_t i = onlyExtras ? 1 : 0; i < which.size(); i++) {
            picked->addObject(m_objects[which[i]]);
        }
        if (!picked->count()) return;
        auto place = static_cast<GameObject*>(picked->objectAtIndex(0))->getPosition();
        this->closeThen([&] {
            editor->deselectAll();
            // Linked objects normally get selected together. That would add the originals to the
            // extra copies, and deleting the selection would delete both.
            bool before = editor->m_linkControlsDisabled;
            editor->m_linkControlsDisabled = true;
            if (picked->count() == 1) editor->selectObject(static_cast<GameObject*>(picked->objectAtIndex(0)), true);
            else editor->selectObjects(picked, true);
            editor->m_linkControlsDisabled = before;
            editor->updateButtons();
            moveCamera(editor, place, std::max(editor->m_editorLayer->m_objectLayer->getScale(), .5f));
        });
    }

    void CheckerPopup::rebuild() {
        m_content->removeAllChildren();
        int counts[check::KINDS] {};
        for (auto const& problem : m_problems) counts[static_cast<int>(problem.kind)]++;

        for (int i = 0; i < check::KINDS; i++) {
            float wide = TABS - 6.f, high = 34.f;
            auto face = plate(i == s_tab ? "GJ_button_02.png" : "GJ_button_04.png", wide, high, .7f);
            label(face, TABS_TEXT[i].name, "bigFont.fnt", {9.f, high / 2.f + 1.f}, .36f, WHITE, {0.f, .5f}, wide - 44.f);
            if (counts[i]) {
                label(
                    face, std::to_string(counts[i]), "bigFont.fnt", {wide - 9.f, high / 2.f + 1.f}, .42f, {255, 200, 60},
                    {1.f, .5f}, 30.f
                );
            }
            else {
                auto tick = icon("GJ_completesIcon_001.png", 15.f);
                tick->setPosition({wide - 17.f, high / 2.f + .5f});
                face->addChild(tick, 2);
            }
            button(m_content, face, {EDGE + wide / 2.f, 194.f - i * 40.f}, [this, i] {
                s_tab = i;
                s_page = 0;
                later(this, [](CheckerPopup* self) { self->rebuild(); });
            });
        }

        float left = EDGE + TABS, wide = W - EDGE - left, middle = left + wide / 2.f;
        label(m_content, TABS_TEXT[s_tab].about, "chatFont.fnt", {middle, 200.f}, .55f, WHITE, {.5f, .5f}, wide - 12.f);

        std::vector<check::Problem const*> list;
        for (auto const& problem : m_problems) {
            if (static_cast<int>(problem.kind) == s_tab) list.push_back(&problem);
        }
        int total = static_cast<int>(list.size());
        int pages = std::max(1, (total + PER_PAGE - 1) / PER_PAGE);
        s_page = std::clamp(s_page, 0, pages - 1);

        if (!total) {
            auto tick = icon("GJ_completesIcon_001.png", 40.f);
            tick->setPosition({middle, 118.f});
            m_content->addChild(tick, 2);
            label(m_content, "Nothing here", "bigFont.fnt", {middle, 84.f}, .45f, WHITE, {.5f, .5f});
            return;
        }

        bool stacked = s_tab == static_cast<int>(check::Kind::Stacked);
        for (int slot = 0; slot < PER_PAGE && s_page * PER_PAGE + slot < total; slot++) {
            auto problem = list[s_page * PER_PAGE + slot];
            float w = wide - 14.f;
            auto face = plate("GJ_button_04.png", w, 22.f);
            label(face, problem->text, "bigFont.fnt", {8.f, 12.f}, .32f, WHITE, {0.f, .5f}, w - 46.f);
            label(
                face, fmt::format("{}%", percentOf(problem->x, m_length)), "bigFont.fnt", {w - 7.f, 12.f}, .28f, PICKED,
                {1.f, .5f}
            );
            button(m_content, face, {middle, 179.f - slot * ROW}, [this, which = problem->objects, stacked] {
                this->select(which, stacked);
            });
        }

        // The bottom line: pages, and for copies a way to get all of them in one go
        float y = EDGE + 14.f;
        if (stacked) {
            auto face = plate("GJ_button_01.png", 150.f, 20.f, .5f);
            label(face, "Select all extra copies", "bigFont.fnt", {75.f, 11.f}, .3f, WHITE, {.5f, .5f}, 138.f);
            button(m_content, face, {left + 85.f, y}, [this] {
                std::vector<size_t> all;
                for (auto const& problem : m_problems) {
                    if (problem.kind == check::Kind::Stacked) {
                        all.insert(all.end(), problem.objects.begin() + 1, problem.objects.end());
                    }
                }
                this->select(all, false);
            });
        }
        if (pages > 1) {
            auto turn = [this, pages](int by) {
                s_page = (s_page + by + pages) % pages;
                later(this, [](CheckerPopup* self) { self->rebuild(); });
            };
            float right = W - EDGE - 16.f;
            auto next = icon("GJ_arrow_03_001.png", 16.f);
            next->setFlipX(true);
            button(m_content, next, {right, y}, [turn] { turn(1); });
            label(m_content, fmt::format("{}/{}", s_page + 1, pages), "bigFont.fnt", {right - 32.f, y + .5f}, .32f, WHITE, {.5f, .5f}, 42.f);
            button(m_content, icon("GJ_arrow_03_001.png", 16.f), {right - 64.f, y}, [turn] { turn(-1); });
        }
    }
}
