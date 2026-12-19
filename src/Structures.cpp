#include "Structures.hpp"
#include "LevelMap.hpp"
#include "PlaceTools.hpp"
#include "Placer.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <unordered_set>

using namespace geode::prelude;

namespace sylen {
    using namespace place;
    using namespace groups;

    namespace groups {
        bool inGroup(GameObject* object, int group) {
            if (!object->m_groups || group <= 0) return false;
            for (int i = 0; i < object->m_groupCount; i++) if ((*object->m_groups)[i] == group) return true;
            return false;
        }

        std::vector<GameObject*> allIn(LevelEditorLayer* layer, int group) {
            std::vector<GameObject*> out;
            if (group <= 0) return out;
            for (auto object : CCArrayExt<GameObject*>(layer->m_objects)) if (inGroup(object, group)) out.push_back(object);
            return out;
        }

        // Takes objects away as one step that can be undone
        void removeAll(EditorUI* editor, std::vector<GameObject*> const& objects) {
            if (objects.empty()) return;
            auto removed = CCArray::create();
            for (auto object : objects) removed->addObject(object);
            for (auto object : objects) {
                editor->deselectObject(object);
                editor->m_editorLayer->removeObject(object, true);
            }
            editor->m_editorLayer->addToUndoList(UndoObject::createWithArray(removed, UndoCommand::DeleteMulti), false);
        }

        // The corners of an object as it's turned, skewed and scaled right now
        std::array<CCPoint, 4> cornersOf(GameObject* object) {
            auto size = object->getContentSize();
            auto corner = [&](float x, float y) {
                return CCPointApplyAffineTransform(ccp(x, y), object->nodeToParentTransform());
            };
            std::array<CCPoint, 4> out {corner(0.f, 0.f), corner(size.width, 0.f), corner(size.width, size.height), corner(0.f, size.height)};
            // Objects can be drawn in a layer of their own, so measure from the object's real place
            auto shift = object->getPosition() - (out[0] + out[2]) / 2.f;
            for (auto& point : out) point = point + shift;
            return out;
        }

        void leave(LevelEditorLayer* layer, GameObject* object, int group) {
            object->removeFromGroup(group);
            layer->removeFromGroup(object, group);
        }

        int fresh(LevelEditorLayer* layer, std::unordered_set<int>& taken) {
            int group = layer->getNextFreeGroupID(taken);
            if (group < 1 || group > 9999) return 0;
            taken.insert(group);
            return group;
        }
    }

    namespace {
        constexpr int MOVE = 901, ROTATE = 1346, SCALE = 2067, SPAWN = 1268, CENTER = 1816;

        // The invisible object to turn and grow around
        Pending middleOf(Structure const& s, CCRect const& bounds) {
            auto groups = fmt::format("{}.{}.{}", s.group, s.center, s.tag);
            return {{{1, std::to_string(CENTER)}, {57, groups}}, CCPoint(bounds.getMidX(), bounds.getMidY())};
        }

        std::unordered_set<int> takenBy(std::vector<Structure> const& list) {
            std::unordered_set<int> out;
            for (auto const& s : list) for (int g : {s.group, s.center, s.tag, s.loopA, s.loopB}) if (g > 0) out.insert(g);
            return out;
        }
    }

    namespace structures {
        matjson::Value toJson(motion::Settings const& s) {
            auto range = [](motion::Range r) {
                auto out = matjson::Value::array();
                out.push(r.from);
                out.push(r.to);
                return out;
            };
            auto out = matjson::Value::object();
            out["x"] = range(s.x);
            out["y"] = range(s.y);
            out["turn"] = range(s.turn);
            out["size"] = range(s.size);
            out["random"] = s.random;
            out["start"] = static_cast<int>(s.start);
            out["offset"] = s.offset;
            out["bar"] = s.bar;
            out["unit"] = static_cast<int>(s.unit);
            out["length"] = s.length;
            out["easing"] = s.easing;
            out["rate"] = s.rate;
            out["lands"] = s.lands;
            out["back"] = s.back;
            out["repeat"] = s.repeat;
            out["snap"] = s.snap;
            return out;
        }

        motion::Settings fromJson(matjson::Value const& json) {
            motion::Settings s;
            auto num = [](matjson::Value const& v, float other) {
                auto n = static_cast<float>(v.asDouble().unwrapOr(other));
                return std::isfinite(n) ? n : other;
            };
            auto range = [&](char const* key, motion::Range other) {
                auto v = json[key];
                if (!v.isArray() || v.size() < 2) return other;
                return motion::Range {num(v[0], other.from), num(v[1], other.to)};
            };
            s.x = range("x", s.x);
            s.y = range("y", s.y);
            s.turn = range("turn", s.turn);
            s.size = range("size", s.size);
            s.random = json["random"].asBool().unwrapOr(s.random);
            s.start = static_cast<motion::Start>(std::clamp<int>(json["start"].asInt().unwrapOr(0), 0, 2));
            s.offset = num(json["offset"], s.offset);
            s.bar = num(json["bar"], s.bar);
            s.unit = static_cast<motion::Unit>(std::clamp<int>(json["unit"].asInt().unwrapOr(0), 0, 2));
            s.length = std::max(0.f, num(json["length"], s.length));
            s.easing = std::clamp<int>(json["easing"].asInt().unwrapOr(s.easing), 0, 18);
            s.rate = num(json["rate"], s.rate);
            s.lands = json["lands"].asBool().unwrapOr(s.lands);
            s.back = json["back"].asBool().unwrapOr(s.back);
            s.repeat = std::clamp<int>(json["repeat"].asInt().unwrapOr(s.repeat), 0, 100);
            s.snap = json["snap"].asBool().unwrapOr(s.snap);
            return s;
        }

        std::vector<Structure> load(GJGameLevel* level) {
            std::vector<Structure> list;
            for (auto const& item : loadFor(level, "structures")) {
                Structure s;
                auto group = [&](char const* key) { return static_cast<int>(item[key].asInt().unwrapOr(0)); };
                s.name = item["name"].asString().unwrapOr("Structure");
                s.group = group("group");
                s.center = group("center");
                s.tag = group("tag");
                s.loopA = group("loop-a");
                s.loopB = group("loop-b");
                s.seed = static_cast<uint32_t>(item["seed"].asInt().unwrapOr(1));
                s.settings = fromJson(item["settings"]);
                s.leaves = item["leaves"].asBool().unwrapOr(false);
                if (item.contains("out")) s.out = fromJson(item["out"]);
                if (s.group > 0 && s.center > 0 && s.tag > 0) list.push_back(std::move(s));
            }
            return list;
        }

        void save(GJGameLevel* level, std::vector<Structure> const& list) {
            auto json = matjson::Value::array();
            for (auto const& s : list) {
                auto item = matjson::Value::object();
                item["name"] = s.name;
                item["group"] = s.group;
                item["center"] = s.center;
                item["tag"] = s.tag;
                item["loop-a"] = s.loopA;
                item["loop-b"] = s.loopB;
                item["seed"] = static_cast<int64_t>(s.seed);
                item["settings"] = toJson(s.settings);
                if (s.leaves) {
                    item["leaves"] = true;
                    item["out"] = toJson(s.out);
                }
                json.push(item);
            }
            saveFor(level, "structures", std::move(json));
        }

        std::vector<GameObject*> members(LevelEditorLayer* layer, Structure const& structure) {
            auto out = allIn(layer, structure.group);
            std::erase_if(out, [&](GameObject* object) { return inGroup(object, structure.tag); });
            return out;
        }

        bool isPlaced(LevelEditorLayer* layer, Structure const& structure) {
            return std::ranges::any_of(CCArrayExt<GameObject*>(layer->m_objects), [&](GameObject* object) {
                return object->isTrigger() && inGroup(object, structure.tag);
            });
        }

        CCRect boundsOf(std::vector<GameObject*> const& objects) {
            float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
            for (auto object : objects) {
                for (auto point : cornersOf(object)) {
                    if (!std::isfinite(point.x) || !std::isfinite(point.y)) continue;
                    left = std::min(left, point.x), right = std::max(right, point.x);
                    bottom = std::min(bottom, point.y), top = std::max(top, point.y);
                }
            }
            if (left > right) return {};
            return {left, bottom, right - left, top - bottom};
        }

        double secondsPer(motion::Unit unit, Tempo const& tempo) {
            switch (unit) {
                case motion::Unit::Beats: return tempo.length();
                case motion::Unit::Bars: return tempo.length() * tempo.perBar;
                default: return 1.0;
            }
        }

        Result<Structure> make(EditorUI* editor, std::vector<Structure> const& others) {
            auto layer = editor->m_editorLayer;
            Ref<CCArray> selection = selectedObjects(editor);
            std::vector<GameObject*> objects;
            for (auto object : CCArrayExt<GameObject*>(selection)) {
                // Triggers and start positions don't move along
                if (object->isTrigger() || object->m_objectID == 31) continue;
                // Nor do the invisible middles of other structures
                if (std::ranges::any_of(others, [&](Structure const& other) { return inGroup(object, other.tag); })) continue;
                objects.push_back(object);
            }
            if (objects.empty()) return Err("Select the objects of your structure first");

            // A copied piece of another structure leaves that one, and keeps its movement
            Structure s;
            std::vector<Structure const*> from;
            for (auto const& other : others) {
                auto inside = std::ranges::count_if(objects, [&](GameObject* object) { return inGroup(object, other.group); });
                if (!inside) continue;
                if (inside == static_cast<long>(members(layer, other).size())) {
                    return Err("That's already \"" + other.name + "\"");
                }
                from.push_back(&other);
                s.settings = other.settings;
                s.leaves = other.leaves;
                s.out = other.out;
            }
            for (auto object : objects) {
                int leaving = std::ranges::count_if(from, [&](auto other) { return inGroup(object, other->group); });
                if (object->m_groupCount - leaving >= 10) return Err("One of these objects is already in 10 groups");
            }

            auto taken = takenBy(others);
            s.group = fresh(layer, taken);
            s.center = fresh(layer, taken);
            s.tag = fresh(layer, taken);
            if (!s.group || !s.center || !s.tag) return Err("There aren't enough free groups left");
            for (int i = 1;; i++) {
                s.name = fmt::format("Structure {}", i);
                if (std::ranges::find(others, s.name, &Structure::name) == others.end()) break;
            }
            s.seed = static_cast<uint32_t>(std::random_device {}() & 0x7fffffff);
            for (auto object : objects) {
                for (auto other : from) if (inGroup(object, other->group)) leave(layer, object, other->group);
                layer->addObjectToGroup(object, s.group);
            }

            // The middle is placed right away, so nothing else takes these groups in the meantime
            auto bounds = boundsOf(objects);
            auto made = createAll(editor, {middleOf(s, bounds)});
            if (!made) return Err(std::move(made).unwrapErr());
            return Ok(std::move(s));
        }

        uint32_t outSeed(uint32_t seed) {
            return seed ^ 0x5bd1e995;
        }

        motion::Plan planOf(motion::Settings const& set, Tempo const& tempo) {
            return motion::plan(set, set.length * (set.unit == motion::Unit::Seconds ? 1.0 : secondsPer(set.unit, tempo)));
        }

        double startOf(
            LevelEditorLayer* layer, Timeline const& line, motion::Settings const& set, Tempo const& tempo, float left, float y
        ) {
            float screen = CCDirector::get()->getWinSize().width;
            double offset = layer->m_levelSettings->m_songOffset, start = 0.0;
            double unit = set.unit == motion::Unit::Seconds ? 1.0 : secondsPer(set.unit, tempo);
            if (set.start == motion::Start::Beat) {
                start = tempo.firstBeat + (set.bar - 1.0) * tempo.length() * tempo.perBar - offset;
            }
            else {
                float player = set.start == motion::Start::Enter ? motion::playerWhenEntering(left, screen)
                                                                 : motion::playerWhenLeaving(left, screen);
                start = line.timeAt(std::max(0.f, player), y);
                start += set.offset * unit;
                if (set.snap) {
                    double beat = tempo.length(), song = start + offset - tempo.firstBeat;
                    start = std::round(song / beat) * beat - offset + tempo.firstBeat;
                }
            }
            return std::max(0.0, start);
        }

        Result<std::string> apply(EditorUI* editor, Structure& s, Tempo const& tempo) {
            auto layer = editor->m_editorLayer;
            auto const& set = s.settings;
            auto wantsTempo = [](motion::Settings const& set) {
                return set.unit != motion::Unit::Seconds || set.start == motion::Start::Beat || set.snap;
            };
            if ((wantsTempo(set) || (s.leaves && wantsTempo(s.out))) && !tempo.isSet()) {
                return Err("Set your song's BPM first, or use seconds without snapping");
            }
            auto objects = members(layer, s);
            if (objects.empty()) return Err("The objects of \"" + s.name + "\" are gone");
            auto rolled = motion::roll(set, s.seed), outRolled = motion::roll(s.out, outSeed(s.seed));
            bool comes = rolled.any(), goes = s.leaves && outRolled.any();
            if (!comes && !goes) return Err("\"" + s.name + "\" has no movement yet");

            auto plan = planOf(set, tempo), outPlan = planOf(s.out, tempo);
            if (comes && set.repeat <= 0 && !plan.forever) return Err("Repeating forever needs a longer movement");
            if (goes && outPlan.forever) return Err("Going out can't repeat forever");
            if (comes && plan.forever && (!s.loopA || (set.back && !s.loopB))) {
                auto taken = takenBy(load(layer->m_level));
                for (int g : {s.group, s.center, s.tag, s.loopA, s.loopB}) if (g > 0) taken.insert(g);
                if (!s.loopA) s.loopA = fresh(layer, taken);
                if (set.back && !s.loopB) s.loopB = fresh(layer, taken);
                if (!s.loopA || (set.back && !s.loopB)) return Err("There aren't enough free groups left");
            }

            auto bounds = boundsOf(objects);
            CCPoint middle {bounds.getMidX(), bounds.getMidY()};
            float screen = CCDirector::get()->getWinSize().width;
            Timeline line(layer, {bounds.getMinX(), middle.y});

            // Rows of triggers above the structure, where they're easy to find
            float row = std::round((bounds.getMaxY() + 45.f) / 30.f) * 30.f + 15.f;
            std::string tag = std::to_string(s.tag), group = std::to_string(s.group), center = std::to_string(s.center);
            std::vector<Pending> pending;
            pending.push_back(middleOf(s, bounds));

            auto place = [&](motion::Settings const& set, motion::Rolled const& rolled, motion::Plan const& plan, double start) {
                float startX = line.xAt(static_cast<float>(start));
                float setupX = 0.f;
                if (plan.setup) {
                    float moved = -rolled.x * motion::UNITS * plan.setup;
                    float player = motion::playerForSetup(bounds.getMinX(), bounds.getMaxX(), moved, screen);
                    // Always a bit before the first movement, also at the very start of the level
                    startX = std::max(startX, 15.f);
                    setupX = std::clamp(player, 0.f, startX - 15.f);
                }

                auto trigger = [&](int id, float x, int at, double length, std::string const& spawnGroup) -> Props& {
                    Pending item;
                    item.props = {{1, std::to_string(id)}, {36, "1"}, {51, group}, {10, f(static_cast<float>(length))}};
                    item.props[57] = spawnGroup.empty() ? tag : tag + "." + spawnGroup;
                    if (!spawnGroup.empty()) {
                        item.props[62] = "1";
                        item.props[87] = "1";
                    }
                    if (length > 0.0 && set.easing > 0) {
                        item.props[30] = std::to_string(set.easing);
                        item.props[85] = f(set.rate);
                    }
                    item.pos = CCPoint(x, row + at * 30.f);
                    pending.push_back(std::move(item));
                    return pending.back().props;
                };
                // "times" is how many legs at once. Below zero goes back.
                auto movement = [&](float x, double length, int times, std::string const& spawnGroup) {
                    if (rolled.moves()) {
                        auto& p = trigger(MOVE, x, 0, length, spawnGroup);
                        p[28] = f(rolled.x * motion::UNITS * times);
                        p[29] = f(rolled.y * motion::UNITS * times);
                        // Without this the trigger's window only shows whole tenths of a block
                        p[393] = "1";
                    }
                    if (rolled.turns()) {
                        auto& p = trigger(ROTATE, x, 1, length, spawnGroup);
                        p[68] = f(rolled.turn * times);
                        p[71] = center;
                    }
                    if (rolled.scales()) {
                        auto& p = trigger(SCALE, x, 2, length, spawnGroup);
                        p[150] = p[151] = f(std::pow(rolled.size, static_cast<float>(std::abs(times))));
                        if (times < 0) p[153] = p[154] = "1"; // divide instead, so it's exactly the old size again
                        p[71] = center;
                    }
                };
                if (plan.setup) movement(setupX, 0.0, -plan.setup, "");
                if (!plan.forever) {
                    for (auto const& leg : plan.legs) {
                        float x = line.xAt(static_cast<float>(start + leg.at));
                        if (plan.setup) x = std::max(x, startX);
                        movement(x, plan.length, leg.way, "");
                    }
                }
                else {
                    std::string a = std::to_string(s.loopA), b = std::to_string(s.loopB);
                    auto spawn = [&](float x, int at, std::string const& in, std::string const& next, double delay) {
                        auto& p = trigger(SPAWN, x, at, 0.0, in);
                        p.erase(10);
                        p[51] = next;
                        if (delay > 0.0) p[63] = f(static_cast<float>(delay));
                    };
                    spawn(startX, 3, "", a, 0.0);
                    movement(startX + 30.f, plan.length, 1, a);
                    spawn(startX + 30.f, 3, a, set.back ? b : a, plan.length);
                    if (set.back) {
                        movement(startX + 60.f, plan.length, -1, b);
                        spawn(startX + 60.f, 3, b, a, plan.length);
                    }
                }
            };

            bool late = false;
            double start = 0.0;
            if (comes) {
                start = startOf(layer, line, set, tempo, bounds.getMinX(), middle.y);
                place(set, rolled, plan, start);
            }
            if (goes) {
                double leaving = startOf(layer, line, s.out, tempo, bounds.getMinX(), middle.y);
                // It can't go out while it's still coming in
                if (comes && !plan.forever && leaving < start + plan.total() - .001) {
                    leaving = start + plan.total();
                    late = true;
                }
                place(s.out, outRolled, outPlan, leaving);
            }

            // Anything else that already moves these objects adds up with this
            std::unordered_set<int> groups;
            for (auto object : objects) {
                for (int i = 0; i < object->m_groupCount; i++) groups.insert((*object->m_groups)[i]);
            }
            bool moved = std::ranges::any_of(CCArrayExt<GameObject*>(layer->m_objects), [&](GameObject* object) {
                int id = object->m_objectID;
                if (!object->isTrigger() || (id != MOVE && id != ROTATE && id != SCALE) || inGroup(object, s.tag)) return false;
                auto effect = typeinfo_cast<EffectGameObject*>(object);
                return effect && groups.contains(effect->m_targetGroupID);
            });

            removeAll(editor, allIn(layer, s.tag));
            auto made = createAll(editor, pending);
            if (!made) return Err(std::move(made).unwrapErr());
            if (moved) return Ok("Other triggers move these objects too, so both add up");
            if (late) return Ok("It goes out right after coming in, there was no time in between");
            if (layer->m_levelSettings->m_platformerMode) return Ok("In a platformer level the timing is only a guess");
            return Ok("");
        }

        void remove(EditorUI* editor, Structure const& s) {
            auto layer = editor->m_editorLayer;
            auto objects = members(layer, s);
            removeAll(editor, allIn(layer, s.tag));
            for (auto object : objects) {
                leave(layer, object, s.group);
            }
            layer->dirtifyTriggers();
            editor->updateButtons();
            editor->updateObjectInfoLabel();
        }

        std::vector<Preset> presets() {
            auto make = [](char const* name, auto change) {
                Preset preset {name, {}, false};
                change(preset.settings);
                return preset;
            };
            using motion::Settings;
            std::vector<Preset> out {
                make("Rise up", [](Settings& s) { s.y = {100, 100}; }),
                make("Drop in", [](Settings& s) { s.y = {-120, -120}; s.easing = 9; }),
                make("Slide in", [](Settings& s) { s.x = {-100, -100}; }),
                make("Spin in", [](Settings& s) { s.y = {60, 60}; s.turn = {180, 180}; s.size = {4, 4}; s.easing = 18; }),
                make("Scattered", [](Settings& s) {
                    s.random = true;
                    s.x = {-100, 100}, s.y = {-80, 80}, s.turn = {-180, 180};
                }),
                make("Fly away", [](Settings& s) { s.start = motion::Start::Leave; s.lands = false; s.y = {120, 120}; s.easing = 2; s.offset = -2; }),
                make("Fall apart", [](Settings& s) {
                    s.start = motion::Start::Leave, s.lands = false, s.random = true, s.easing = 2, s.offset = -2;
                    s.x = {-30, 30}, s.y = {-150, -80}, s.turn = {-120, 120};
                }),
                make("Floating", [](Settings& s) { s.y = {10, 10}; s.lands = false; s.back = true; s.repeat = 0; s.easing = 13; s.length = 4; s.offset = -4; }),
                make("Spinning", [](Settings& s) { s.turn = {90, 90}; s.lands = false; s.repeat = 0; s.easing = 0; s.offset = -4; }),
                make("Beat bounce", [](Settings& s) { s.size = {1.15f, 1.15f}; s.lands = false; s.back = true; s.repeat = 8; s.length = .5f; }),
            };
            auto mine = Mod::get()->getSavedValue<matjson::Value>("move-presets", matjson::Value::array());
            if (mine.isArray()) {
                for (auto const& item : mine) {
                    out.push_back({item["name"].asString().unwrapOr("Preset"), fromJson(item["settings"]), true});
                }
            }
            return out;
        }

        void savePreset(std::string const& name, motion::Settings const& settings) {
            deletePreset(name); // the same name replaces the old one
            auto mine = Mod::get()->getSavedValue<matjson::Value>("move-presets", matjson::Value::array());
            if (!mine.isArray()) mine = matjson::Value::array();
            auto item = matjson::Value::object();
            item["name"] = name;
            item["settings"] = toJson(settings);
            mine.push(item);
            Mod::get()->setSavedValue("move-presets", mine);
            (void)Mod::get()->saveData();
        }

        void deletePreset(std::string const& name) {
            auto mine = Mod::get()->getSavedValue<matjson::Value>("move-presets", matjson::Value::array());
            auto left = matjson::Value::array();
            if (mine.isArray()) {
                for (auto const& item : mine) if (item["name"].asString().unwrapOr("") != name) left.push(item);
            }
            Mod::get()->setSavedValue("move-presets", left);
        }
    }

    bool MotionPreview::play(
        EditorUI* editor, std::vector<Structure> const& list, Tempo const& tempo, float stagger, geode::Function<void()> done
    ) {
        std::vector<Ghost> ghosts;
        std::vector<GameObject*> everything;
        size_t shapes = 0;
        for (size_t i = 0; i < list.size(); i++) {
            auto const& s = list[i];
            auto objects = structures::members(editor->m_editorLayer, s);
            if (objects.empty()) continue;
            auto bounds = structures::boundsOf(objects);
            Ghost ghost;
            ghost.middle = CCPoint(bounds.getMidX(), bounds.getMidY());
            ghost.settings = s.settings;
            ghost.rolled = motion::roll(s.settings, s.seed);
            ghost.plan = structures::planOf(s.settings, tempo);
            ghost.wait = i * stagger * (s.settings.unit == motion::Unit::Seconds ? 1.0 : structures::secondsPer(s.settings.unit, tempo));
            if (s.leaves) {
                ghost.leaves = true;
                ghost.out = s.out;
                ghost.outRolled = motion::roll(s.out, structures::outSeed(s.seed));
                ghost.outPlan = structures::planOf(s.out, tempo);
                // A short rest instead of the whole time it's on the screen
                double there = !ghost.rolled.any() ? 0.0 : ghost.plan.forever ? ghost.plan.total() * 2.0 : ghost.plan.total();
                ghost.outWait = ghost.wait + there + .7;
            }
            // Thousands of outlines would only be slow and impossible to read
            size_t skip = objects.size() / 400 + 1;
            for (size_t n = 0; n < objects.size() && shapes < 3000; n += skip, shapes++) {
                ghost.shapes.push_back(cornersOf(objects[n]));
            }
            ghosts.push_back(std::move(ghost));
            everything.insert(everything.end(), objects.begin(), objects.end());
        }
        return show(editor, std::move(ghosts), structures::boundsOf(everything), std::move(done));
    }

    bool MotionPreview::show(EditorUI* editor, std::vector<Ghost> ghosts, CCRect around, geode::Function<void()> done) {
        if (ghosts.empty()) return false;
        auto layer = editor->m_editorLayer;
        auto node = new MotionPreview();
        node->init();
        node->autorelease();
        for (auto const& ghost : ghosts) {
            double length = ghost.plan.forever ? std::max(ghost.plan.total() * 2.0, 2.0) : ghost.plan.total();
            node->m_end = std::max(node->m_end, ghost.wait + length);
            if (ghost.leaves) node->m_end = std::max(node->m_end, ghost.outWait + ghost.outPlan.total());
        }
        node->m_ghosts = std::move(ghosts);
        node->m_end = std::min(node->m_end, 12.0) + .5;
        node->m_done = std::move(done);
        node->m_draw = CCDrawNode::create();
        node->addChild(node->m_draw);

        moveCamera(editor, {around.getMidX(), around.getMidY()}, layer->m_objectLayer->getScale());
        layer->m_objectLayer->addChild(node, 10000);
        node->scheduleUpdate();
        return true;
    }

    void MotionPreview::update(float dt) {
        m_time += std::min(dt, .1f);
        m_draw->clear();
        if (m_time > m_end) {
            auto done = std::move(m_done);
            this->retain();
            this->autorelease();
            this->removeFromParent();
            if (done) done();
            return;
        }
        for (auto const& ghost : m_ghosts) {
            auto pose = motion::poseAt(ghost.plan, ghost.settings, ghost.rolled, m_time - ghost.wait);
            if (ghost.leaves) pose = motion::both(pose, motion::poseAt(ghost.outPlan, ghost.out, ghost.outRolled, m_time - ghost.outWait));
            float seen = 1.f;
            if (ghost.fade) {
                double length = ghost.plan.length, gone = m_time - ghost.wait;
                seen = length > 0.0 ? static_cast<float>(std::clamp(gone / length, 0.0, 1.0)) : gone >= 0.0 ? 1.f : 0.f;
                if (ghost.fade == 2) seen = 1.f - seen;
                if (seen <= .01f) continue;
            }
            float angle = -CC_DEGREES_TO_RADIANS(pose.turn), c = std::cos(angle), s = std::sin(angle);
            for (auto shape : ghost.shapes) {
                for (auto& point : shape) {
                    auto p = (point - ghost.middle) * pose.size;
                    point = ghost.middle + CCPoint(p.x * c - p.y * s + pose.x, p.x * s + p.y * c + pose.y);
                }
                m_draw->drawPolygon(shape.data(), 4, {.35f, 1.f, 1.f, .22f * seen}, .5f, {.35f, 1.f, 1.f, .9f * seen});
            }
        }
    }
}
