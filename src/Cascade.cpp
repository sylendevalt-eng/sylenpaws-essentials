#include "Cascade.hpp"
#include "LevelMap.hpp"
#include "Placer.hpp"

#include <algorithm>
#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>

using namespace geode::prelude;

namespace sylen {
    using namespace ui;
    using namespace place;

    namespace {
        constexpr int MOVE = 901, ALPHA = 1007, ROTATE = 1346, SCALE = 2067, CENTER = 1816, START = 31;
        constexpr float W = 430.f, H = 290.f, EDGE = 14.f, PANEL_Y = 76.f, PANEL_H = 180.f, LEFT_W = 168.f;
        constexpr float RIGHT = EDGE + LEFT_W + 8.f, RIGHT_W = W - EDGE - RIGHT;
        constexpr size_t MOST = 400;

        // What was used last is the best guess for the next one
        std::optional<Cascade> s_last;

        uint32_t newSeed() {
            return static_cast<uint32_t>(std::random_device {}() & 0x7fffffff);
        }

        void tell(std::string const& text, NotificationIcon icon = NotificationIcon::Warning) {
            Notification::create(text, icon, 2.f)->show();
        }
    }

    namespace cascades {
        std::vector<Cascade> load(GJGameLevel* level) {
            std::vector<Cascade> list;
            for (auto const& item : loadFor(level, "cascades")) {
                Cascade c;
                auto whole = [&](char const* key, int other, int most) {
                    return std::clamp<int>(item[key].asInt().unwrapOr(other), 0, most);
                };
                auto number = [&](char const* key, float other) {
                    auto n = static_cast<float>(item[key].asDouble().unwrapOr(other));
                    return std::isfinite(n) ? n : other;
                };
                auto numbers = [&](char const* key) {
                    std::vector<int> out;
                    if (item[key].isArray()) for (auto const& v : item[key]) out.push_back(static_cast<int>(v.asInt().unwrapOr(0)));
                    return out;
                };
                c.tag = whole("tag", 0, 9999);
                c.groups = numbers("groups");
                c.centers = numbers("centers");
                c.seed = static_cast<uint32_t>(item["seed"].asInt().unwrapOr(1));
                c.split = static_cast<cascade::Split>(whole("split", 0, 3));
                c.wide = number("wide", 1.f);
                c.order = static_cast<cascade::Order>(whole("order", 0, 6));
                c.next = static_cast<Cascade::Next>(whole("next", 0, 3));
                c.step = number("step", .25f);
                c.fade = static_cast<Cascade::Fade>(whole("fade", 0, 2));
                c.motion = structures::fromJson(item["motion"]);
                if (c.tag > 0 && !c.groups.empty()) list.push_back(std::move(c));
            }
            return list;
        }

        void save(GJGameLevel* level, std::vector<Cascade> const& list) {
            auto json = matjson::Value::array();
            for (auto const& c : list) {
                auto numbers = [](std::vector<int> const& from) {
                    auto out = matjson::Value::array();
                    for (int n : from) out.push(n);
                    return out;
                };
                auto item = matjson::Value::object();
                item["tag"] = c.tag;
                item["groups"] = numbers(c.groups);
                item["centers"] = numbers(c.centers);
                item["seed"] = static_cast<int64_t>(c.seed);
                item["split"] = static_cast<int>(c.split);
                item["wide"] = c.wide;
                item["order"] = static_cast<int>(c.order);
                item["next"] = static_cast<int>(c.next);
                item["step"] = c.step;
                item["fade"] = static_cast<int>(c.fade);
                item["motion"] = structures::toJson(c.motion);
                json.push(item);
            }
            saveFor(level, "cascades", std::move(json));
        }
    }

    CascadePopup* CascadePopup::create(EditorUI* editor) {
        auto ret = new CascadePopup();
        if (ret->init(editor)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool CascadePopup::init(EditorUI* editor) {
        m_editor = editor;
        auto layer = editor->m_editorLayer;
        m_list = cascades::load(layer->m_level);
        m_tempo = tempos::load(layer->m_level);

        // Without its triggers a cascade is gone, and its groups may be used for something else by now
        std::unordered_map<int, bool> ours;
        for (auto const& c : m_list) ours[c.tag] = false;
        std::unordered_set<int> strange;
        for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) {
            for (int n = 0; object->m_groups && n < object->m_groupCount; n++) {
                auto found = ours.find((*object->m_groups)[n]);
                if (found == ours.end()) continue;
                found->second = true;
                if (!object->isTrigger() && object->m_objectID != CENTER) strange.insert(found->first);
            }
        }
        std::erase_if(m_list, [&](Cascade const& c) { return !ours[c.tag] || strange.contains(c.tag); });

        // Opening it with something from a cascade changes that one
        Ref<CCArray> selection = selectedObjects(editor);
        for (size_t i = 0; i < m_list.size() && m_index < 0; i++) {
            auto const& c = m_list[i];
            std::unordered_set<int> own(c.groups.begin(), c.groups.end());
            own.insert(c.tag);
            for (auto object : CCArrayExt<GameObject*>(selection)) {
                for (int n = 0; object->m_groups && n < object->m_groupCount; n++) {
                    if (own.contains((*object->m_groups)[n])) m_index = static_cast<int>(i);
                }
            }
        }
        for (auto object : CCArrayExt<GameObject*>(selection)) {
            // Triggers, start positions and the invisible middles don't move along
            auto at = object->getPosition();
            if (object->isTrigger() || object->m_objectID == START || object->m_objectID == CENTER) continue;
            if (std::isfinite(at.x) && std::isfinite(at.y)) m_selected.push_back(object);
        }
        if (m_index >= 0) {
            m_cascade = m_list[m_index];
            std::unordered_set<int> own(m_cascade.groups.begin(), m_cascade.groups.end());
            for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) {
                if (object->isTrigger() || groups::inGroup(object, m_cascade.tag)) continue;
                for (int n = 0; object->m_groups && n < object->m_groupCount; n++) {
                    if (!own.contains((*object->m_groups)[n])) continue;
                    m_objects.push_back(object);
                    break;
                }
            }
            if (m_objects.empty()) m_index = -1; // only its triggers are left
        }
        if (m_index < 0) {
            if (m_selected.empty()) {
                tell("Select the objects for the cascade first");
                return false;
            }
            this->startNew();
        }

        if (!Popup::init(W, H)) return false;
        this->setID("cascade-popup"_spr);
        label(m_mainLayer, "Cascade", "goldFont.fnt", {30.f, H - 20.f}, .75f, WHITE);
        box(m_mainLayer, "square02b_001.png", {EDGE, PANEL_Y, LEFT_W, PANEL_H}, BROWN, 255);
        box(m_mainLayer, "square02b_001.png", {RIGHT, PANEL_Y, RIGHT_W, PANEL_H}, BROWN, 255);
        m_content = this->area();
        this->rebuild();
        return true;
    }

    void CascadePopup::startNew() {
        m_index = -1;
        m_objects = m_selected;
        m_cascade = s_last.value_or(Cascade {});
        if (!s_last) m_cascade.motion.length = 1.f;
        m_cascade.tag = 0;
        m_cascade.groups.clear();
        m_cascade.centers.clear();
        m_cascade.seed = newSeed();
        // Without a BPM beats mean nothing yet
        if (!m_tempo.isSet()) {
            auto& c = m_cascade;
            if (c.next == Cascade::Next::Beats || c.next == Cascade::Next::Bars) c.next = Cascade::Next::Seconds, c.step = .1f;
            if (c.motion.unit != motion::Unit::Seconds) c.motion.unit = motion::Unit::Seconds, c.motion.length = .5f;
            if (c.motion.start == motion::Start::Beat) c.motion.start = motion::Start::Enter;
            c.motion.snap = false;
        }
    }

    std::vector<CascadePopup::Piece> CascadePopup::pieces() {
        auto const& c = m_cascade;
        std::vector<cascade::Thing> things;
        for (auto object : m_objects) things.push_back({object->getPositionX(), object->getPositionY(), object->m_linkedGroup});
        auto cut = cascade::cut(things, c.split, c.wide * 30.f);
        // Measuring thousands of pieces that can't be used anyway would only be slow
        bool tooMany = cut.size() > MOST;
        std::vector<Piece> out;
        std::vector<cascade::Spot> spots;
        for (auto const& part : cut) {
            Piece piece;
            for (size_t i : part) piece.objects.push_back(m_objects[i]);
            if (!tooMany) {
                piece.bounds = structures::boundsOf(piece.objects);
                // In columns only left and right matter, or a tall one would count as further away
                spots.push_back({
                    c.split == cascade::Split::Rows ? 0.f : piece.bounds.getMidX(),
                    c.split == cascade::Split::Columns ? 0.f : piece.bounds.getMidY()
                });
            }
            out.push_back(std::move(piece));
        }
        auto steps = cascade::steps(spots, c.order, c.seed);
        for (size_t i = 0; i < steps.size(); i++) out[i].steps = steps[i];
        return out;
    }

    std::string CascadePopup::problem(std::vector<Piece> const& pieces) {
        auto const& c = m_cascade;
        auto const& m = c.motion;
        if (pieces.empty()) return "Select the objects for the cascade first";
        if (pieces.size() > MOST) return fmt::format("That makes {} pieces, {} is the most", pieces.size(), MOST);
        if (!motion::roll(m, c.seed).any() && c.fade == Cascade::Fade::None) return "Set a movement or a fade first";
        bool beats = m.unit != motion::Unit::Seconds || m.start == motion::Start::Beat || m.snap || c.next == Cascade::Next::Beats
            || c.next == Cascade::Next::Bars;
        if (beats && !m_tempo.isSet()) return "Set your song's BPM first, or use seconds without snapping";
        return "";
    }

    // When a piece starts, in seconds from the start of the level
    double CascadePopup::waitOf(Piece const& piece, float left, Timeline const& line) {
        auto const& c = m_cascade;
        auto layer = m_editor->m_editorLayer;
        auto start = [&](float x) { return structures::startOf(layer, line, c.motion, m_tempo, x, piece.bounds.getMidY()); };
        if (c.next == Cascade::Next::Enters) return start(piece.bounds.getMinX());
        auto unit = c.next == Cascade::Next::Beats ? motion::Unit::Beats : c.next == Cascade::Next::Bars ? motion::Unit::Bars : motion::Unit::Seconds;
        return start(left) + piece.steps * std::max(0.f, c.step) * (unit == motion::Unit::Seconds ? 1.0 : structures::secondsPer(unit, m_tempo));
    }

    void CascadePopup::preview() {
        auto pieces = this->pieces();
        if (auto text = this->problem(pieces); !text.empty()) return tell(text);
        auto const& c = m_cascade;
        auto around = structures::boundsOf(m_objects);
        Timeline line(m_editor->m_editorLayer, {around.getMinX(), around.getMidY()});
        std::vector<MotionPreview::Ghost> ghosts;
        double first = 1e9;
        size_t shapes = 0, skip = m_objects.size() / 3000 + 1;
        for (auto const& piece : pieces) {
            MotionPreview::Ghost ghost;
            ghost.middle = CCPoint(piece.bounds.getMidX(), piece.bounds.getMidY());
            ghost.settings = c.motion;
            ghost.rolled = motion::roll(c.motion, c.seed);
            ghost.plan = structures::planOf(c.motion, m_tempo);
            ghost.fade = static_cast<int>(c.fade);
            ghost.wait = this->waitOf(piece, around.getMinX(), line);
            first = std::min(first, ghost.wait);
            for (auto object : piece.objects) if (shapes++ % skip == 0) ghost.shapes.push_back(groups::cornersOf(object));
            ghosts.push_back(std::move(ghost));
        }
        for (auto& ghost : ghosts) ghost.wait -= first;
        bool playing = MotionPreview::show(m_editor, std::move(ghosts), around, [self = Ref(this)] {
            if (self->getParent()) self->setVisible(true);
        });
        if (playing) this->setVisible(false);
    }

    void CascadePopup::apply() {
        auto pieces = this->pieces();
        if (auto text = this->problem(pieces); !text.empty()) return tell(text);
        auto editor = m_editor;
        auto layer = editor->m_editorLayer;
        auto& c = m_cascade;
        auto rolled = motion::roll(c.motion, c.seed);
        auto plan = structures::planOf(c.motion, m_tempo);
        bool centers = rolled.turns() || rolled.scales();

        std::unordered_set<int> old(c.groups.begin(), c.groups.end());
        old.insert(m_leaving.begin(), m_leaving.end());
        for (auto object : m_objects) {
            int leaving = 0;
            for (int n = 0; object->m_groups && n < object->m_groupCount; n++) leaving += old.contains((*object->m_groups)[n]);
            if (object->m_groupCount - leaving >= 10) return tell("One of these objects is already in 10 groups");
        }

        // Groups it already had are used again
        std::unordered_set<int> taken;
        for (auto const& other : m_list) {
            taken.insert(other.tag);
            taken.insert(other.groups.begin(), other.groups.end());
            taken.insert(other.centers.begin(), other.centers.end());
        }
        for (auto const& s : structures::load(layer->m_level)) for (int g : {s.group, s.center, s.tag, s.loopA, s.loopB}) taken.insert(g);
        auto next = c;
        if (!next.tag) next.tag = groups::fresh(layer, taken);
        bool enough = next.tag > 0;
        auto fill = [&](std::vector<int>& list, size_t count) {
            list.resize(std::min(list.size(), count));
            while (enough && list.size() < count) {
                int group = groups::fresh(layer, taken);
                enough = group > 0;
                if (enough) list.push_back(group);
            }
        };
        fill(next.groups, pieces.size());
        if (centers) fill(next.centers, pieces.size());
        else next.centers.clear();
        if (!enough) return tell("There aren't enough free groups left");

        // Work everything out before anything changes
        auto around = structures::boundsOf(m_objects);
        Timeline line(layer, {around.getMinX(), around.getMidY()});
        float screen = CCDirector::get()->getWinSize().width;
        float bottom = std::round((around.getMaxY() + 45.f) / 30.f) * 30.f + 15.f;
        cascade::Rows rows;
        std::vector<Pending> pending;
        std::string tag = std::to_string(next.tag);
        for (size_t i = 0; i < pieces.size(); i++) {
            auto const& piece = pieces[i];
            std::string group = std::to_string(next.groups[i]), center = centers ? std::to_string(next.centers[i]) : "";
            if (centers) {
                pending.push_back({
                    {{1, std::to_string(CENTER)}, {57, group + "." + center + "." + tag}},
                    CCPoint(piece.bounds.getMidX(), piece.bounds.getMidY())
                });
            }
            auto trigger = [&](int id, float x, double length) -> Props& {
                Pending item;
                item.props = {{1, std::to_string(id)}, {36, "1"}, {51, group}, {10, f(static_cast<float>(length))}, {57, tag}};
                if (id != ALPHA && length > 0.0 && c.motion.easing > 0) {
                    item.props[30] = std::to_string(c.motion.easing);
                    item.props[85] = f(c.motion.rate);
                }
                item.pos = CCPoint(x, bottom + rows.take(x) * 30.f);
                pending.push_back(std::move(item));
                return pending.back().props;
            };
            auto movement = [&](float x, double length, int way) {
                if (rolled.moves()) {
                    auto& p = trigger(MOVE, x, length);
                    p[28] = f(rolled.x * motion::UNITS * way);
                    p[29] = f(rolled.y * motion::UNITS * way);
                    p[393] = "1";
                }
                if (rolled.turns()) {
                    auto& p = trigger(ROTATE, x, length);
                    p[68] = f(rolled.turn * way);
                    p[71] = center;
                }
                if (rolled.scales()) {
                    auto& p = trigger(SCALE, x, length);
                    p[150] = p[151] = f(rolled.size);
                    if (way < 0) p[153] = p[154] = "1";
                    p[71] = center;
                }
            };

            float x = line.xAt(static_cast<float>(this->waitOf(piece, around.getMinX(), line)));
            bool appears = c.fade == Cascade::Fade::In;
            if ((plan.setup && rolled.any()) || appears) {
                // Out of sight and before its own start, also at the very start of the level
                x = std::max(x, 15.f);
                float moved = plan.setup ? -rolled.x * motion::UNITS : 0.f;
                float player = motion::playerForSetup(piece.bounds.getMinX(), piece.bounds.getMaxX(), moved, screen);
                float setup = std::clamp(player, 0.f, x - 15.f);
                if (plan.setup) movement(setup, 0.0, -1);
                if (appears) trigger(ALPHA, setup, 0.0)[35] = "0";
            }
            movement(x, plan.length, 1);
            if (c.fade != Cascade::Fade::None) trigger(ALPHA, x, plan.length)[35] = appears ? "1" : "0";
        }

        groups::removeAll(editor, groups::allIn(layer, next.tag));
        for (auto object : m_objects) {
            std::vector<int> leaving;
            for (int n = 0; object->m_groups && n < object->m_groupCount; n++) {
                if (old.contains((*object->m_groups)[n])) leaving.push_back((*object->m_groups)[n]);
            }
            for (int group : leaving) groups::leave(layer, object, group);
        }
        for (size_t i = 0; i < pieces.size(); i++) {
            for (auto object : pieces[i].objects) layer->addObjectToGroup(object, next.groups[i]);
        }
        auto made = createAll(editor, pending);

        c = next;
        m_leaving.clear();
        if (m_index < 0) {
            m_index = static_cast<int>(m_list.size());
            m_list.push_back(c);
        }
        else m_list[m_index] = c;
        cascades::save(layer->m_level, m_list);
        s_last = c;
        if (!made) tell(made.unwrapErr());
        else if (layer->m_levelSettings->m_platformerMode) tell("Applied. In a platformer level the timing is only a guess", NotificationIcon::Info);
        else tell(fmt::format("Applied to {} pieces", pieces.size()), NotificationIcon::Success);
        this->rebuildSoon();
    }

    void CascadePopup::remove() {
        createQuickPopup("Remove cascade", "Remove this cascade?\nIts objects stay where they are.", "Cancel", "Remove", [self = Ref(this)](auto, bool yes) {
            if (!yes || self->m_index < 0) return;
            auto layer = self->m_editor->m_editorLayer;
            groups::removeAll(self->m_editor, groups::allIn(layer, self->m_cascade.tag));
            for (int group : self->m_cascade.groups) {
                for (auto object : self->m_objects) if (groups::inGroup(object, group)) groups::leave(layer, object, group);
            }
            self->m_list.erase(self->m_list.begin() + self->m_index);
            cascades::save(layer->m_level, self->m_list);
            layer->dirtifyTriggers();
            self->m_editor->updateButtons();
            self->m_editor->updateObjectInfoLabel();
            self->closeThen([] {});
        });
    }

    void CascadePopup::rebuildSoon() {
        later(this, [](CascadePopup* self) { self->rebuild(); });
    }

    void CascadePopup::showSummary() {
        auto pieces = this->pieces();
        std::string text = this->problem(pieces);
        bool fine = text.empty();
        if (fine) {
            int steps = 0;
            for (auto const& piece : pieces) steps = std::max(steps, piece.steps);
            text = fmt::format("{} piece{}", pieces.size(), pieces.size() == 1 ? "" : "s");
            if (m_cascade.next != Cascade::Next::Enters) {
                double step = m_cascade.next == Cascade::Next::Seconds ? 1.0
                    : structures::secondsPer(m_cascade.next == Cascade::Next::Bars ? motion::Unit::Bars : motion::Unit::Beats, m_tempo);
                double length = steps * std::max(0.f, m_cascade.step) * step + structures::planOf(m_cascade.motion, m_tempo).total();
                text += fmt::format(", takes {} seconds in total", tidyNumber(static_cast<float>(length)));
            }
        }
        m_summary->setString(text.c_str());
        m_summary->setColor(fine ? PICKED : ccColor3B {255, 200, 60});
        m_summary->limitLabelWidth(W - EDGE * 2.f - 8.f, .55f, .1f);
    }

    void CascadePopup::rebuild() {
        m_content->removeAllChildren();
        auto& c = m_cascade;
        auto& m = c.motion;
        // Every stepper goes around through its choices
        auto turn = [this](auto& value, int by, int count) {
            value = static_cast<std::remove_reference_t<decltype(value)>>((static_cast<int>(value) + by + count) % count);
            this->rebuildSoon();
        };

        // The selection isn't the whole cascade, so maybe something else is meant, like a copy
        if (m_index >= 0 && !m_selected.empty() && m_selected.size() != m_objects.size()) {
            textButton(m_content, "Only selected, as new", "GJ_button_04.png", {W - EDGE - 72.f, H - 19.f}, 144.f, 20.f, [this] {
                // The selected ones leave the old cascade when the new one is applied
                auto from = m_cascade;
                this->startNew();
                m_cascade = from;
                m_cascade.tag = 0;
                m_cascade.centers.clear();
                m_cascade.seed = newSeed();
                m_leaving = std::move(m_cascade.groups);
                m_cascade.groups.clear();
                this->rebuildSoon();
            });
        }
        else {
            label(
                m_content, fmt::format("{}, {} object{}", m_index < 0 ? "New" : "Editing", m_objects.size(), m_objects.size() == 1 ? "" : "s"),
                "bigFont.fnt", {W - EDGE - 4.f, H - 19.f}, .36f, WHITE, {1.f, .5f}, 190.f
            );
        }

        // Left: what every piece does
        label(m_content, "Movement", "goldFont.fnt", {EDGE + 10.f, 242.f}, .45f, WHITE);
        auto row = [&](int at, char const* name, motion::Range& range) {
            float y = 219.f - at * 22.f;
            label(m_content, name, "bigFont.fnt", {EDGE + 10.f, y + .5f}, .34f, WHITE, {0.f, .5f}, 52.f);
            numberBox(m_content, {EDGE + 112.f, y}, 84.f, 17.f, tidyNumber(range.from), [this, &range](float v) {
                range = {v, v};
                this->showSummary();
            });
        };
        row(0, "X", m.x);
        row(1, "Y", m.y);
        row(2, "Turn", m.turn);
        row(3, "Size", m.size);
        static constexpr char const* FADES[] {"None", "Appears", "Disappears"};
        label(m_content, "Fade", "bigFont.fnt", {EDGE + 10.f, 131.5f}, .34f, WHITE, {0.f, .5f}, 52.f);
        stepper(m_content, {EDGE + 110.f, 131.f}, 102.f, FADES[static_cast<int>(c.fade)], [this, turn](int by) { turn(m_cascade.fade, by, 3); });
        label(m_content, "X and Y: 10 is one block", "chatFont.fnt", {EDGE + LEFT_W / 2.f, 111.f}, .45f, WHITE, {.5f, .5f}, LEFT_W - 14.f);
        checkBox(m_content, {EDGE + 18.f, 92.f}, "Snap to beat", 74.f, m.snap, [this] {
            m_cascade.motion.snap = !m_cascade.motion.snap;
            this->rebuildSoon();
        });
        if (c.order == cascade::Order::Random && c.next != Cascade::Next::Enters) {
            textButton(m_content, "Shuffle", "GJ_button_02.png", {EDGE + 135.f, 92.f}, 56.f, 18.f, [this] {
                m_cascade.seed = newSeed();
                this->rebuildSoon();
            });
        }

        // Right: the pieces and their timing
        constexpr float LABEL = RIGHT + 9.f, MIDDLE = RIGHT + 147.f, LONG = 144.f;
        auto line = [&](int at, char const* name) {
            float y = 244.f - at * 19.4f;
            label(m_content, name, "bigFont.fnt", {LABEL, y + .5f}, .32f, WHITE, {0.f, .5f}, 64.f);
            return y;
        };
        static constexpr char const* UNITS[] {"Beats", "Bars", "Seconds", "As it enters"};
        static constexpr char const* STARTS[] {"Enters screen", "Leaves screen", "On a bar"};

        float y = line(0, "Pieces");
        stepper(m_content, {MIDDLE, y}, LONG, cascade::SPLITS[static_cast<int>(c.split)], [this, turn](int by) { turn(m_cascade.split, by, 4); });
        if (c.split == cascade::Split::Columns || c.split == cascade::Split::Rows) {
            y = line(1, c.split == cascade::Split::Columns ? "Width" : "Height");
            numberBox(m_content, {MIDDLE - 46.f, y}, 48.f, 15.5f, tidyNumber(c.wide), [this](float v) {
                m_cascade.wide = v > 0.f ? v : 1.f;
                this->showSummary();
            });
            label(m_content, "blocks each", "chatFont.fnt", {MIDDLE - 16.f, y}, .5f, WHITE, {0.f, .5f}, 84.f);
        }
        bool enters = c.next == Cascade::Next::Enters;
        y = line(2, enters ? "" : "Order");
        if (!enters) stepper(m_content, {MIDDLE, y}, LONG, cascade::ORDERS[static_cast<int>(c.order)], [this, turn](int by) { turn(m_cascade.order, by, 7); });
        y = line(3, "Starts");
        stepper(m_content, {MIDDLE, y}, LONG, STARTS[static_cast<int>(m.start)], [this](int by) {
            auto& c = m_cascade;
            c.motion.start = static_cast<motion::Start>((static_cast<int>(c.motion.start) + by + 3) % 3);
            // On one bar they would all start together
            if (c.motion.start == motion::Start::Beat && c.next == Cascade::Next::Enters) c.next = Cascade::Next::Beats;
            this->rebuildSoon();
        });
        bool bar = m.start == motion::Start::Beat;
        y = line(4, bar ? "Bar" : "Later by");
        numberBox(m_content, {MIDDLE - 46.f, y}, 48.f, 15.5f, tidyNumber(bar ? m.bar : m.offset), [this, bar](float v) {
            (bar ? m_cascade.motion.bar : m_cascade.motion.offset) = v;
        });
        label(m_content, bar ? "2.5 is halfway" : "-2 starts earlier", "chatFont.fnt", {MIDDLE - 16.f, y}, .5f, WHITE, {0.f, .5f}, 84.f);
        y = line(5, "Next after");
        if (!enters) {
            numberBox(m_content, {MIDDLE - 46.f, y}, 48.f, 15.5f, tidyNumber(c.step, 3), [this](float v) {
                m_cascade.step = std::max(0.f, v);
                this->showSummary();
            });
        }
        stepper(m_content, {enters ? MIDDLE : MIDDLE + 28.f, y}, enters ? LONG : 88.f, UNITS[static_cast<int>(c.next)], [this, turn, bar](int by) {
            turn(m_cascade.next, by, bar ? 3 : 4);
        });
        y = line(6, "Lasts");
        numberBox(m_content, {MIDDLE - 46.f, y}, 48.f, 15.5f, tidyNumber(m.length), [this](float v) {
            m_cascade.motion.length = std::max(0.f, v);
            this->showSummary();
        });
        stepper(m_content, {MIDDLE + 28.f, y}, 88.f, UNITS[static_cast<int>(m.unit)], [this, turn](int by) { turn(m_cascade.motion.unit, by, 3); });
        y = line(7, "Easing");
        stepper(m_content, {MIDDLE, y}, LONG, motion::EASINGS[m.easing], [this, turn](int by) { turn(m_cascade.motion.easing, by, 19); });
        y = line(8, "Built spot");
        stepper(m_content, {MIDDLE, y}, LONG, m.lands ? "Is the end" : "Is the start", [this](int) {
            m_cascade.motion.lands = !m_cascade.motion.lands;
            this->rebuildSoon();
        });

        m_summary = label(m_content, "", "chatFont.fnt", {W / 2.f, 62.f}, .55f, PICKED, {.5f, .5f});
        this->showSummary();
        if (m_index >= 0) {
            textButton(m_content, "Remove", "GJ_button_06.png", {EDGE + 44.f, 32.f}, 84.f, 28.f, [this] { this->remove(); });
        }
        textButton(m_content, "Preview", "GJ_button_02.png", {W / 2.f, 32.f}, 120.f, 30.f, [this] { this->preview(); });
        textButton(m_content, "Apply", "GJ_button_01.png", {W - EDGE - 60.f, 32.f}, 118.f, 30.f, [this] { this->apply(); });
    }
}
