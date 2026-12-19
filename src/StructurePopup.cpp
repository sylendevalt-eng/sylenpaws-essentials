#include "StructurePopup.hpp"
#include "LevelMap.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <random>
#include <set>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;

    namespace {
        constexpr float W = 400.f, H = 250.f, EDGE = 14.f, ROW = 27.f;
        constexpr int PER_PAGE = 5;

        std::optional<motion::Settings> s_copied;

        uint32_t newSeed() {
            return static_cast<uint32_t>(std::random_device {}() & 0x7fffffff);
        }

        void tell(std::string const& text, NotificationIcon icon = NotificationIcon::Warning) {
            Notification::create(text, icon, 2.f)->show();
        }
    }

    StructuresPopup* StructuresPopup::create(EditorUI* editor, float length) {
        auto ret = new StructuresPopup();
        if (ret->init(editor, length)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool StructuresPopup::init(EditorUI* editor, float length) {
        if (!Popup::init(W, H)) return false;
        this->setID("structures-popup"_spr);
        m_editor = editor;
        m_length = length;
        label(m_mainLayer, "Structures", "goldFont.fnt", {30.f, H - 22.f}, .8f, WHITE);
        box(m_mainLayer, "square02b_001.png", {EDGE, 70.f, W - EDGE * 2.f, 142.f}, BROWN, 255);
        m_content = this->area();
        m_list = structures::load(editor->m_editorLayer->m_level);
        this->rebuild();
        return true;
    }

    void StructuresPopup::makeNew() {
        auto made = structures::make(m_editor, m_list);
        if (!made) return tell(made.unwrapErr());
        m_list.push_back(made.unwrap());
        structures::save(m_editor->m_editorLayer->m_level, m_list);
        auto editor = m_editor;
        float length = m_length;
        int group = m_list.back().group;
        this->closeThen([&] {
            if (auto popup = StructurePopup::create(editor, {group}, length)) popup->show();
        });
    }

    void StructuresPopup::syncAll() {
        auto level = m_editor->m_editorLayer->m_level;
        auto tempo = tempos::load(level);
        int done = 0;
        std::string problem;
        for (auto& s : m_list) {
            // Only the ones that are in use. The rest is still being worked on.
            if (!structures::isPlaced(m_editor->m_editorLayer, s)) continue;
            auto result = structures::apply(m_editor, s, tempo);
            if (result) done++;
            else problem = result.unwrapErr();
        }
        structures::save(level, m_list);
        if (!problem.empty()) tell(problem);
        else tell(done ? fmt::format("Updated {} structure{}", done, done == 1 ? "" : "s") : "Nothing to update yet", NotificationIcon::Success);
    }

    void StructuresPopup::remove(size_t index) {
        if (index >= m_list.size()) return;
        createQuickPopup(
            "Remove structure",
            fmt::format("Remove the movement of <cy>{}</c>?\nIts objects stay where they are.", m_list[index].name), "Cancel", "Remove",
            [self = Ref(this), group = m_list[index].group](auto, bool confirmed) {
                if (!confirmed) return;
                auto found = std::ranges::find(self->m_list, group, &Structure::group);
                if (found == self->m_list.end()) return;
                structures::remove(self->m_editor, *found);
                self->m_list.erase(found);
                self->m_ticked.erase(group);
                structures::save(self->m_editor->m_editorLayer->m_level, self->m_list);
                self->rebuild();
            }
        );
    }

    void StructuresPopup::rebuild() {
        m_content->removeAllChildren();
        auto layer = m_editor->m_editorLayer;
        int total = static_cast<int>(m_list.size()), pages = std::max(1, (total + PER_PAGE - 1) / PER_PAGE);
        m_page = std::clamp(m_page, 0, pages - 1);
        auto redo = [this] { later(this, [](StructuresPopup* self) { self->rebuild(); }); };

        if (!total) {
            label(
                m_content, "Select the objects of something that should move, then press New structure.", "chatFont.fnt",
                {W / 2.f, 141.f}, .65f, WHITE, {.5f, .5f}, W - 60.f
            );
        }
        else {
            checkBox(m_content, {W - 92.f, H - 22.f}, "Tick all", 60.f, static_cast<int>(m_ticked.size()) == total, [this, total, redo] {
                bool all = static_cast<int>(m_ticked.size()) == total;
                m_ticked.clear();
                if (!all) for (auto const& s : m_list) m_ticked.insert(s.group);
                redo();
            });
        }

        // Looking through the level once is enough for the whole page
        std::map<int, std::vector<GameObject*>> inside;
        std::set<int> placed;
        for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) {
            for (int i = 0; object->m_groups && i < object->m_groupCount; i++) {
                int group = (*object->m_groups)[i];
                for (int slot = 0; slot < PER_PAGE && m_page * PER_PAGE + slot < total; slot++) {
                    auto const& s = m_list[m_page * PER_PAGE + slot];
                    if (group == s.group) inside[s.group].push_back(object);
                    if (group == s.tag && object->isTrigger()) placed.insert(s.group);
                }
            }
        }

        for (int slot = 0; slot < PER_PAGE && m_page * PER_PAGE + slot < total; slot++) {
            size_t index = m_page * PER_PAGE + slot;
            auto const& s = m_list[index];
            float y = 196.f - slot * ROW;
            bool ticked = m_ticked.contains(s.group);
            button(m_content, icon(ticked ? "GJ_checkOn_001.png" : "GJ_checkOff_001.png", 18.f), {EDGE + 15.f, y}, [this, group = s.group, redo] {
                if (!m_ticked.erase(group)) m_ticked.insert(group);
                redo();
            });

            constexpr float WIDE = 258.f;
            auto const& objects = inside[s.group];
            auto middle = structures::boundsOf(objects);
            auto face = plate(placed.contains(s.group) ? "GJ_button_02.png" : "GJ_button_04.png", WIDE, 23.f);
            label(face, s.name, "bigFont.fnt", {9.f, 12.5f}, .36f, WHITE, {0.f, .5f}, 120.f);
            // The invisible middle isn't one of the user's objects
            int count = std::max(0, static_cast<int>(objects.size()) - 1);
            label(
                face,
                !count ? "objects gone" : !placed.contains(s.group) ? "not applied yet"
                    : fmt::format("{} object{}, {}%", count, count == 1 ? "" : "s", percentOf(middle.getMidX(), m_length)),
                "chatFont.fnt", {WIDE - 8.f, 12.f}, .5f, WHITE, {1.f, .5f}, 110.f
            );
            button(m_content, face, {EDGE + 28.f + WIDE / 2.f, y}, [this, group = s.group] {
                auto editor = m_editor;
                float length = m_length;
                this->closeThen([&] {
                    if (auto popup = StructurePopup::create(editor, {group}, length)) popup->show();
                });
            });
            button(m_content, icon("GJ_searchIcon_001.png", 17.f), {318.f, y}, [this, middle, count] {
                if (!count) return;
                auto editor = m_editor;
                this->closeThen([&] {
                    moveCamera(editor, {middle.getMidX(), middle.getMidY()}, std::max(editor->m_editorLayer->m_objectLayer->getScale(), .5f));
                });
            });
            button(m_content, icon("GJ_chatBtn_001.png", 17.f), {341.f, y}, [this, group = s.group, name = s.name] {
                auto popup = NamePopup::create("Rename structure", name, "Name", [self = Ref(this), group](std::string name) {
                    auto found = std::ranges::find(self->m_list, group, &Structure::group);
                    if (found == self->m_list.end()) return;
                    found->name = name;
                    structures::save(self->m_editor->m_editorLayer->m_level, self->m_list);
                    self->rebuild();
                });
                if (popup) popup->show();
            });
            button(m_content, icon("GJ_trashBtn_001.png", 17.f), {364.f, y}, [this, index] { this->remove(index); });
        }
        this->pageArrows(m_content, 141.f, pages, [this, pages](int by) {
            later(this, [pages, by](StructuresPopup* self) {
                self->m_page = (self->m_page + by + pages) % pages;
                self->rebuild();
            });
        });

        textButton(m_content, "New structure", "GJ_button_01.png", {88.f, 40.f}, 140.f, 28.f, [this] { this->makeNew(); });
        textButton(
            m_content, fmt::format("Edit ticked ({})", m_ticked.size()).c_str(), m_ticked.empty() ? "GJ_button_04.png" : "GJ_button_02.png",
            {222.f, 40.f}, 116.f, 28.f, [this] {
                if (m_ticked.empty()) return tell("Tick the structures you want to change together");
                std::vector<int> groups(m_ticked.begin(), m_ticked.end());
                auto editor = m_editor;
                float length = m_length;
                this->closeThen([&] {
                    if (auto popup = StructurePopup::create(editor, groups, length)) popup->show();
                });
            }
        );
        // After adding speed portals or changing the BPM the triggers are in the wrong place
        textButton(m_content, "Re-sync all", "GJ_button_04.png", {337.f, 40.f}, 98.f, 28.f, [this, redo] {
            this->syncAll();
            redo();
        });
    }

    namespace {
        constexpr float SW = 430.f, SH = 290.f, PANEL_Y = 108.f, PANEL_H = 148.f, LEFT_W = 190.f;
        constexpr float RIGHT = EDGE + LEFT_W + 8.f, RIGHT_W = SW - EDGE - RIGHT;
    }

    StructurePopup* StructurePopup::create(EditorUI* editor, std::vector<int> const& groups, float length) {
        auto ret = new StructurePopup();
        if (ret->init(editor, groups, length)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool StructurePopup::init(EditorUI* editor, std::vector<int> const& groups, float length) {
        if (!Popup::init(SW, SH)) return false;
        this->setID("structure-popup"_spr);
        m_editor = editor;
        m_lengthOfLevel = length;
        auto level = editor->m_editorLayer->m_level;
        m_list = structures::load(level);
        m_tempo = tempos::load(level);
        for (size_t i = 0; i < m_list.size(); i++) {
            if (std::ranges::find(groups, m_list[i].group) != groups.end()) m_chosen.push_back(i);
        }
        if (m_chosen.empty()) return false;
        // From left to right, so staggering follows the level
        std::map<size_t, float> place;
        for (size_t i : m_chosen) place[i] = structures::boundsOf(structures::members(editor->m_editorLayer, m_list[i])).getMinX();
        std::ranges::stable_sort(m_chosen, {}, [&](size_t i) { return place[i]; });
        auto const& first = m_list[m_chosen.front()];
        m_settings = first.settings;
        m_leaves = first.leaves;
        m_other = first.out;
        // Without a BPM beats mean nothing yet
        if (!m_tempo.isSet() && m_settings == motion::Settings {}) {
            m_settings.unit = motion::Unit::Seconds;
            m_settings.length = 1.f;
            m_settings.snap = false;
        }

        bool one = m_chosen.size() == 1;
        label(
            m_mainLayer, one ? m_list[m_chosen[0]].name : fmt::format("{} structures", m_chosen.size()), "goldFont.fnt",
            {30.f, SH - 20.f}, .7f, WHITE, {0.f, .5f}, 176.f
        );
        box(m_mainLayer, "square02b_001.png", {EDGE, PANEL_Y, LEFT_W, PANEL_H}, BROWN, 255);
        box(m_mainLayer, "square02b_001.png", {RIGHT, PANEL_Y, RIGHT_W, PANEL_H}, BROWN, 255);
        m_content = this->area();
        this->rebuild();
        return true;
    }

    void StructurePopup::rebuildSoon() {
        later(this, [](StructurePopup* self) { self->rebuild(); });
    }

    std::vector<Structure> StructurePopup::result() {
        std::vector<Structure> out;
        for (size_t i = 0; i < m_chosen.size(); i++) {
            auto s = m_list[m_chosen[i]];
            s.settings = m_goingOut ? m_other : m_settings;
            s.leaves = m_leaves;
            s.out = m_goingOut ? m_settings : m_other;
            for (auto set : {&s.settings, &s.out}) {
                if (set->start == motion::Start::Beat) {
                    // The start is counted in bars, the delay in whatever unit is picked
                    double bar = m_tempo.isSet() ? m_tempo.length() * m_tempo.perBar : 1.0;
                    double unit = set->unit == motion::Unit::Seconds || !m_tempo.isSet() ? 1.0 : structures::secondsPer(set->unit, m_tempo);
                    set->bar += static_cast<float>(i * m_stagger * unit / bar);
                }
                else set->offset += i * m_stagger;
            }
            out.push_back(std::move(s));
        }
        return out;
    }

    void StructurePopup::store() {
        structures::save(m_editor->m_editorLayer->m_level, m_list);
    }

    void StructurePopup::apply() {
        auto changed = this->result();
        int done = 0;
        std::string problem, warning;
        for (size_t i = 0; i < changed.size(); i++) {
            auto result = structures::apply(m_editor, changed[i], m_tempo);
            if (!result) {
                problem = result.unwrapErr();
                continue;
            }
            done++;
            if (!result.unwrap().empty()) warning = result.unwrap();
            m_list[m_chosen[i]] = changed[i];
        }
        this->store();
        if (!done) return tell(problem);
        if (!problem.empty()) tell(problem);
        else if (!warning.empty()) tell("Applied. " + warning, NotificationIcon::Info);
        else tell(done == 1 ? "Applied!" : fmt::format("Applied to {} structures", done), NotificationIcon::Success);
        // What was just staggered shouldn't be staggered again on top
        if (m_stagger != 0.f) {
            auto const& first = m_list[m_chosen.front()];
            m_settings = m_goingOut ? first.out : first.settings;
            m_other = m_goingOut ? first.settings : first.out;
        }
        this->rebuildSoon();
    }

    void StructurePopup::preview() {
        auto list = this->result();
        if (std::ranges::none_of(list, [](Structure const& s) {
                return motion::roll(s.settings, s.seed).any() || (s.leaves && motion::roll(s.out, structures::outSeed(s.seed)).any());
            })) {
            return tell("Set a movement first");
        }
        if ((m_settings.unit != motion::Unit::Seconds || (m_leaves && m_other.unit != motion::Unit::Seconds)) && !m_tempo.isSet()) {
            return tell("Set your song's BPM first, or use seconds");
        }
        // The window steps aside, but stays there to keep clicks away from the level
        bool playing = MotionPreview::play(m_editor, list, m_tempo, m_stagger, [self = Ref(this)] {
            if (self->getParent()) self->setVisible(true);
        });
        if (playing) this->setVisible(false);
        else tell("The objects of this structure are gone");
    }

    void StructurePopup::reroll() {
        for (size_t i : m_chosen) m_list[i].seed = newSeed();
        this->showSummary();
    }

    void StructurePopup::back() {
        auto editor = m_editor;
        float length = m_lengthOfLevel;
        this->closeThen([&] {
            if (auto popup = StructuresPopup::create(editor, length)) popup->show();
        });
    }

    void StructurePopup::showSummary() {
        std::string text;
        if (m_chosen.size() > 1) {
            text = m_settings.random ? "Each structure gets its own random values" : "All of them move the same way";
        }
        else {
            auto seed = m_list[m_chosen[0]].seed;
            auto r = motion::roll(m_settings, m_goingOut ? structures::outSeed(seed) : seed);
            if (r.x != 0.f) text += fmt::format("X {}   ", tidyNumber(r.x));
            if (r.y != 0.f) text += fmt::format("Y {}   ", tidyNumber(r.y));
            if (r.turns()) text += fmt::format("Turn {}   ", tidyNumber(r.turn));
            if (r.scales()) text += fmt::format("Size x{}   ", tidyNumber(r.size));
            text = text.empty() ? "No movement yet" : (m_settings.random ? "Rolled: " : "Moves: ") + text;
        }
        m_summary->setString(text.c_str());
        m_summary->limitLabelWidth(m_settings.random ? 290.f : 380.f, .55f, .1f);
    }

    // Something going out always starts where it was built, and can't go on forever
    void StructurePopup::fitTab() {
        if (!m_goingOut) return;
        m_settings.lands = false;
        m_settings.repeat = std::max(1, m_settings.repeat);
        if (m_settings.start == motion::Start::Enter) m_settings.start = motion::Start::Leave;
    }

    void StructurePopup::openTab(bool goingOut) {
        if (goingOut == m_goingOut) return;
        // The first time it simply goes back to where it came from
        if (goingOut && !m_leaves) {
            m_leaves = true;
            m_other = motion::opposite(m_settings);
        }
        std::swap(m_settings, m_other);
        m_goingOut = goingOut;
        this->rebuildSoon();
    }

    void StructurePopup::rebuild() {
        m_content->removeAllChildren();
        auto& s = m_settings;

        // Green when it's used, blue when it's open
        textButton(
            m_content, "Coming in", !m_goingOut ? "GJ_button_02.png" : "GJ_button_01.png", {SW - EDGE - 141.f, SH - 19.f}, 90.f, 20.f,
            [this] { this->openTab(false); }
        );
        textButton(
            m_content, "Going out", m_goingOut ? "GJ_button_02.png" : m_leaves ? "GJ_button_01.png" : "GJ_button_04.png",
            {SW - EDGE - 45.f, SH - 19.f}, 90.f, 20.f, [this] { this->openTab(true); }
        );

        // Left: where it goes
        label(m_content, "Movement", "goldFont.fnt", {EDGE + 10.f, 242.f}, .45f, WHITE);
        checkBox(m_content, {EDGE + 112.f, 242.f}, "Random", 60.f, s.random, [this] {
            auto& s = m_settings;
            s.random = !s.random;
            // Without random the second number isn't used, so start from a sensible one
            if (s.random) for (auto range : {&s.x, &s.y, &s.turn, &s.size}) if (range->from == range->to && range != &s.size) range->to = -range->from;
            this->rebuildSoon();
        });
        auto row = [&](int at, char const* name, motion::Range& range) {
            float y = 217.f - at * 25.f;
            label(m_content, name, "bigFont.fnt", {EDGE + 10.f, y + .5f}, .34f, WHITE, {0.f, .5f}, 52.f);
            numberBox(m_content, {EDGE + (s.random ? 91.f : 120.f), y}, s.random ? 50.f : 84.f, 17.f, tidyNumber(range.from), [this, &range](float v) {
                range.from = v;
                if (!m_settings.random) range.to = v;
                this->showSummary();
            });
            if (!s.random) return;
            label(m_content, "to", "bigFont.fnt", {EDGE + 126.f, y + .5f}, .26f, WHITE, {.5f, .5f});
            numberBox(m_content, {EDGE + 161.f, y}, 50.f, 17.f, tidyNumber(range.to), [this, &range](float v) {
                range.to = v;
                this->showSummary();
            });
        };
        row(0, "X", s.x);
        row(1, "Y", s.y);
        row(2, "Turn", s.turn);
        row(3, "Size", s.size);
        if (m_goingOut) {
            textButton(m_content, "Opposite of coming in", "GJ_button_04.png", {EDGE + LEFT_W / 2.f, 119.f}, 150.f, 17.f, [this] {
                m_settings = motion::opposite(m_other);
                this->rebuildSoon();
            });
        }
        else label(m_content, "X and Y: 10 is one block. Size: 1 is normal.", "chatFont.fnt", {EDGE + LEFT_W / 2.f, 118.f}, .45f, WHITE, {.5f, .5f}, LEFT_W - 14.f);

        // Right: when and how
        constexpr float LABEL = RIGHT + 9.f, MIDDLE = RIGHT + 135.f;
        auto line = [&](int at, char const* name) {
            float y = 242.f - at * 21.f;
            label(m_content, name, "bigFont.fnt", {LABEL, y + .5f}, .32f, WHITE, {0.f, .5f}, 62.f);
            return y;
        };
        static constexpr char const* UNITS[] {"Beats", "Bars", "Seconds"};
        static constexpr char const* STARTS[] {"Enters screen", "Leaves screen", "On a bar"};
        auto turn = [this](auto& value, int by, int count) {
            value = static_cast<std::remove_reference_t<decltype(value)>>((static_cast<int>(value) + by + count) % count);
            this->rebuildSoon();
        };

        float y = line(0, "Starts");
        stepper(m_content, {MIDDLE, y}, 124.f, STARTS[static_cast<int>(s.start)], [this, turn](int by) { turn(m_settings.start, by, 3); });
        if (s.start == motion::Start::Beat) {
            y = line(1, "Bar");
            numberBox(m_content, {MIDDLE - 36.f, y}, 48.f, 16.f, tidyNumber(s.bar), [this](float v) { m_settings.bar = v; });
            label(m_content, "2.5 is halfway", "chatFont.fnt", {MIDDLE - 6.f, y}, .45f, WHITE, {0.f, .5f}, 68.f);
        }
        else {
            y = line(1, "Later by");
            numberBox(m_content, {MIDDLE - 36.f, y}, 48.f, 16.f, tidyNumber(s.offset), [this](float v) { m_settings.offset = v; });
            label(m_content, "-2 starts earlier", "chatFont.fnt", {MIDDLE - 6.f, y}, .45f, WHITE, {0.f, .5f}, 68.f);
        }
        y = line(2, "Lasts");
        numberBox(m_content, {MIDDLE - 36.f, y}, 48.f, 16.f, tidyNumber(s.length), [this](float v) { m_settings.length = std::max(0.f, v); });
        stepper(m_content, {MIDDLE + 28.f, y}, 70.f, UNITS[static_cast<int>(s.unit)], [this, turn](int by) { turn(m_settings.unit, by, 3); });
        y = line(3, "Easing");
        stepper(m_content, {MIDDLE, y}, 124.f, motion::EASINGS[s.easing], [this, turn](int by) { turn(m_settings.easing, by, 19); });
        if (m_goingOut) {
            y = line(4, "Goes out");
            stepper(m_content, {MIDDLE, y}, 124.f, "Yes", [this](int) {
                this->openTab(false);
                m_leaves = false;
            });
        }
        else {
            y = line(4, "Built spot");
            stepper(m_content, {MIDDLE, y}, 124.f, s.lands ? "Is the end" : "Is the start", [this](int) {
                m_settings.lands = !m_settings.lands;
                this->rebuildSoon();
            });
        }
        y = line(5, "Repeat");
        stepper(m_content, {MIDDLE, y}, 124.f, s.repeat <= 0 ? "Forever" : s.repeat == 1 ? "Once" : fmt::format("{} times", s.repeat), [this](int by) {
            // Forever comes before once and after the highest number
            m_settings.repeat = (m_settings.repeat + by + 33) % 33;
            if (m_goingOut && m_settings.repeat == 0) m_settings.repeat = by > 0 ? 1 : 32;
            this->rebuildSoon();
        });
        checkBox(m_content, {LABEL + 8.f, 117.f}, "Back and forth", 78.f, s.back, [this] {
            m_settings.back = !m_settings.back;
            this->rebuildSoon();
        });
        if (s.start != motion::Start::Beat) {
            checkBox(m_content, {LABEL + 112.f, 117.f}, "Snap to beat", 66.f, s.snap, [this] {
                m_settings.snap = !m_settings.snap;
                this->rebuildSoon();
            });
        }

        // What comes out of it
        m_summary = label(m_content, "", "chatFont.fnt", {EDGE + 4.f, 94.f}, .55f, PICKED);
        if (s.random) textButton(m_content, "Re-roll", "GJ_button_02.png", {SW - EDGE - 38.f, 94.f}, 74.f, 19.f, [this] { this->reroll(); });
        this->showSummary();

        // Presets
        auto presets = structures::presets();
        m_preset = std::clamp(m_preset, 0, static_cast<int>(presets.size()) - 1);
        auto chosen = presets[m_preset];
        label(m_content, "Preset", "bigFont.fnt", {EDGE + 4.f, 66.5f}, .34f, WHITE);
        stepper(m_content, {EDGE + 109.f, 66.f}, 118.f, chosen.name, [this, count = static_cast<int>(presets.size())](int by) {
            m_preset = (m_preset + by + count) % count;
            this->rebuildSoon();
        });
        textButton(m_content, "Use", "GJ_button_02.png", {EDGE + 193.f, 66.f}, 42.f, 20.f, [this, chosen] {
            m_settings = chosen.settings;
            this->fitTab();
            if (!m_tempo.isSet() && m_settings.unit != motion::Unit::Seconds) {
                // Half a second for every beat, like 120 BPM
                m_settings.length *= .5f;
                m_settings.offset *= .5f;
                m_settings.unit = motion::Unit::Seconds;
                m_settings.snap = false;
            }
            this->rebuildSoon();
        });
        textButton(m_content, "Save as", "GJ_button_01.png", {EDGE + 251.f, 66.f}, 66.f, 20.f, [this] {
            auto popup = NamePopup::create("Save preset", "", "Preset name", [self = Ref(this)](std::string name) {
                structures::savePreset(name, self->m_settings);
                self->m_preset = static_cast<int>(structures::presets().size()) - 1;
                self->rebuild();
            });
            if (popup) popup->show();
        });
        if (chosen.mine) {
            button(m_content, icon("GJ_trashBtn_001.png", 17.f), {EDGE + 298.f, 66.f}, [this, name = chosen.name] {
                createQuickPopup("Delete preset", fmt::format("Delete <cy>{}</c>?", name), "Cancel", "Delete", [self = Ref(this), name](auto, bool yes) {
                    if (!yes) return;
                    structures::deletePreset(name);
                    self->rebuild();
                });
            });
        }
        if (m_chosen.size() > 1) {
            label(m_content, "Stagger", "bigFont.fnt", {SW - EDGE - 40.f, 66.5f}, .3f, WHITE, {1.f, .5f}, 44.f);
            numberBox(m_content, {SW - EDGE - 19.f, 66.f}, 36.f, 16.f, tidyNumber(m_stagger), [this](float v) { m_stagger = v; });
        }

        textButton(m_content, "All", "GJ_button_05.png", {EDGE + 24.f, 32.f}, 46.f, 26.f, [this] { this->back(); });
        textButton(m_content, "Copy", "GJ_button_04.png", {EDGE + 78.f, 32.f}, 54.f, 26.f, [this] {
            s_copied = m_settings;
            tell("Movement copied", NotificationIcon::Success);
        });
        textButton(m_content, "Paste", "GJ_button_04.png", {EDGE + 138.f, 32.f}, 58.f, 26.f, [this] {
            if (!s_copied) return tell("Copy a movement first");
            m_settings = *s_copied;
            this->fitTab();
            this->rebuildSoon();
        });
        textButton(m_content, "Preview", "GJ_button_02.png", {EDGE + 221.f, 32.f}, 96.f, 30.f, [this] { this->preview(); });
        textButton(m_content, "Apply", "GJ_button_01.png", {SW - EDGE - 58.f, 32.f}, 114.f, 30.f, [this] { this->apply(); });
    }
}
