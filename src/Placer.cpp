#include "Placer.hpp"

#include <set>
#include <unordered_set>

using namespace geode::prelude;

namespace sylen {
    namespace {
        // An object's saved text as number -> value
        using Props = std::map<int, std::string>;

        constexpr float NORMAL_SPEED = 311.5801f; // units per second at 1x

        std::string f(float v) {
            return fmt::format("{:.4f}", v);
        }

        Props parse(std::string const& data) {
            Props props;
            auto parts = string::split(data, ",");
            for (size_t i = 0; i + 1 < parts.size(); i += 2) {
                if (auto key = numFromString<int>(parts[i])) {
                    props[key.unwrap()] = parts[i + 1];
                }
            }
            return props;
        }

        std::string write(Props const& props) {
            std::string out;
            // The game expects the object ID first
            if (auto id = props.find(1); id != props.end()) out += "1," + id->second;
            for (auto const& [key, value] : props) {
                if (key != 1) out += fmt::format(",{},{}", key, value);
            }
            return out + ";";
        }

        float getNum(Props const& props, int key) {
            auto it = props.find(key);
            if (it == props.end()) return 0.f;
            return numFromString<float>(it->second).unwrapOr(0.f);
        }

        // Turns times into positions, following speed portals like the music line does.
        struct Timeline {
            LevelEditorLayer* layer;
            bool exact;

            Timeline(LevelEditorLayer* layer, CCPoint around) : layer(layer) {
                // Platformer levels have no fixed scroll speed. Also check that the
                // game's own maths agrees with itself before trusting it.
                exact = !layer->m_levelSettings->m_platformerMode;
                if (exact) {
                    float back = xAt(timeAt(around.x, around.y));
                    exact = std::isfinite(back) && std::abs(back - around.x) < 30.f;
                }
            }

            float timeAt(float x, float y) const {
                if (!exact) return x / NORMAL_SPEED;
                return layer->timeForPos({x, y}, 0, 0, false, 0);
            }

            float xAt(float time) const {
                if (!exact) return time * NORMAL_SPEED;
                return layer->posForTime(time).x;
            }
        };

        CCPoint viewCenter(EditorUI* ui) {
            auto win = CCDirector::get()->getWinSize();
            CCPoint screen {win.width / 2.f, (win.height + ui->m_toolbarHeight) / 2.f};
            return ui->m_editorLayer->m_objectLayer->convertToNodeSpace(screen);
        }

        float startTime(LevelEditorLayer* layer, Timeline const& line, CCPoint center, Timing const& timing) {
            float time = std::max(0.f, line.timeAt(center.x, center.y));
            if (timing.snap) {
                float beat = 60.f / timing.bpm;
                float offset = layer->m_levelSettings->m_songOffset - timing.firstBeat;
                float snapped = std::round((time + offset) / beat) * beat - offset;
                while (snapped < 0.f) snapped += beat;
                time = snapped;
            }
            return time;
        }

        struct Pending {
            Props props;
            CCPoint pos;
        };

        // Creates everything as one undo step, then selects it.
        Result<int> createAll(EditorUI* ui, std::vector<Pending> const& pending) {
            auto layer = ui->m_editorLayer;
            auto created = CCArray::create();

            for (auto item : pending) {
                item.props[2] = f(item.pos.x);
                item.props[3] = f(item.pos.y - 90.f); // saved heights start at the ground
                auto made = layer->createObjectsFromString(write(item.props), true, true);
                if (!made) continue;
                for (auto obj : CCArrayExt<GameObject*>(made)) {
                    // Make sure it's exactly where we wanted it
                    auto diff = item.pos - obj->getPosition();
                    if (std::abs(diff.x) > .01f || std::abs(diff.y) > .01f) {
                        ui->moveObject(obj, diff);
                    }
                    LevelEditorLayer::updateObjectLabel(obj);
                    created->addObject(obj);
                }
            }

            if (created->count() == 0) {
                return Err("The game didn't add any objects");
            }

            layer->addToUndoList(UndoObject::createWithArray(created, UndoCommand::Paste), false);
            layer->dirtifyTriggers();

            if (Mod::get()->getSettingValue<bool>("select-placed")) {
                ui->deselectAll();
                ui->selectObjects(created, true);
            }
            ui->updateButtons();
            ui->updateObjectInfoLabel();
            return Ok(static_cast<int>(created->count()));
        }

        // Settings that hold a group number
        constexpr std::array<int, 5> GROUP_KEYS {51, 71, 395, 401, 448};

        bool keyIsGroup(Props const& props, int key) {
            int id = static_cast<int>(getNum(props, 1));
            // These use number 51 for a colour channel instead
            if (key == 51 && (id == 2919 || (id == 1006 && getNum(props, 52) != 1.f))) return false;
            if (key == 71 && id == 2913) return false;
            return true;
        }

        void remapList(Props& props, int key, std::map<int, int> const& remap, int stride) {
            auto it = props.find(key);
            if (it == props.end()) return;
            auto parts = string::split(it->second, ".");
            for (size_t i = 0; i < parts.size(); i += stride) {
                if (auto num = numFromString<int>(parts[i])) {
                    if (auto found = remap.find(num.unwrap()); found != remap.end()) {
                        parts[i] = std::to_string(found->second);
                    }
                }
            }
            it->second = string::join(parts, ".");
        }

        void remapGroups(Props& props, std::map<int, int> const& remap) {
            for (int key : GROUP_KEYS) {
                auto it = props.find(key);
                if (it == props.end() || !keyIsGroup(props, key)) continue;
                auto found = remap.find(static_cast<int>(getNum(props, key)));
                if (found != remap.end()) it->second = std::to_string(found->second);
            }
            remapList(props, 57, remap, 1);  // groups the object is in
            remapList(props, 274, remap, 1); // groups it's the parent of
            remapList(props, 152, remap, 2); // advanced random: group, chance, group, chance
        }
    }

    CCArray* selectedObjects(EditorUI* ui) {
        if (ui->m_selectedObject) return CCArray::createWithObject(ui->m_selectedObject);
        auto out = CCArray::create();
        if (ui->m_selectedObjects) out->addObjectsFromArray(ui->m_selectedObjects);
        return out;
    }

    Result<int> placeSteps(EditorUI* ui, std::vector<Step> const& steps, Timing const& timing) {
        auto layer = ui->m_editorLayer;
        if (timing.bpm < 1.f) return Err("Enter your song's BPM first");
        if (steps.empty()) return Err("This effect is turned all the way down");

        int group = 0;
        Ref<CCArray> selection = selectedObjects(ui);
        bool needsGroup = std::ranges::any_of(steps, [](Step const& s) { return s.targetsSelection; });
        if (needsGroup) {
            if (selection->count() == 0) return Err("Select the objects you want first");
            group = layer->getNextFreeGroupID({});
            if (group < 1 || group > 9999) return Err("No free groups left");
            for (auto obj : CCArrayExt<GameObject*>(selection)) {
                if (obj->m_groupCount >= 10) {
                    return Err("One of the selected objects already has 10 groups");
                }
            }
            for (auto obj : CCArrayExt<GameObject*>(selection)) {
                layer->addObjectToGroup(obj, group);
            }
        }

        auto center = viewCenter(ui);
        Timeline line(layer, center);
        float start = startTime(layer, line, center, timing);
        float beat = 60.f / timing.bpm;

        // Put each kind of trigger on its own row, so they're easy to tell apart
        std::vector<Kind> rows;
        std::vector<Pending> pending;
        int early = 0;
        for (auto const& step : steps) {
            auto row = std::ranges::find(rows, step.kind);
            if (row == rows.end()) row = rows.insert(rows.end(), step.kind);
            float y = std::round(center.y / 30.f) * 30.f + 15.f - 30.f * static_cast<float>(row - rows.begin());

            Pending item;
            item.props = step.props;
            item.props[1] = std::to_string(step.objectID);
            item.props[36] = "1";
            if (step.targetsSelection) item.props[51] = std::to_string(group);

            float length = step.length * beat;
            if (step.kind == Kind::Pulse) {
                item.props[45] = "0";
                item.props[46] = "0";
                item.props[47] = f(length);
            }
            else if (!item.props.contains(10)) {
                item.props[10] = f(length);
            }

            float time = start + step.beat * beat;
            float x;
            if (step.earlySetup) {
                // 3 seconds early, so objects are hidden before they're on screen
                x = std::min(line.xAt(std::max(0.f, time - 3.f)), line.xAt(time) - 15.f) + 5.f * early++;
            }
            else {
                x = line.xAt(time);
            }
            item.pos = CCPoint{x, y};
            pending.push_back(std::move(item));
        }
        return createAll(ui, pending);
    }

    Result<UserPreset> captureSelection(EditorUI* ui, std::string name, float bpm) {
        auto layer = ui->m_editorLayer;
        if (bpm < 1.f) return Err("Enter your song's BPM first");
        Ref<CCArray> selection = selectedObjects(ui);
        if (selection->count() == 0) return Err("Select the triggers you want to save first");
        if (selection->count() > 2000) return Err("That's too many objects (2000 at most)");

        UserPreset preset;
        preset.name = std::move(name);
        preset.bpm = bpm;

        // The effect starts at the first trigger, or the first object if there are none
        GameObject* first = nullptr;
        bool firstIsTrigger = false;
        for (auto obj : CCArrayExt<GameObject*>(selection)) {
            bool trigger = obj->isTrigger();
            bool better = !first
                || (trigger && !firstIsTrigger)
                || (trigger == firstIsTrigger && obj->getPositionX() < first->getPositionX());
            if (better) {
                first = obj;
                firstIsTrigger = trigger;
            }
        }
        auto origin = first->getPosition();
        Timeline line(layer, origin);
        float originTime = line.timeAt(origin.x, origin.y);
        float beat = 60.f / bpm;

        std::set<int> groups;
        for (auto obj : CCArrayExt<GameObject*>(selection)) {
            UserPreset::Obj saved;
            std::string data = obj->getSaveString(layer);
            while (!data.empty() && data.back() == ';') data.pop_back();
            auto props = parse(data);
            props.erase(108); // don't link copies to the originals

            for (auto const& part : string::split(props.contains(57) ? props[57] : "", ".")) {
                if (auto num = numFromString<int>(part); num && num.unwrap() > 0) groups.insert(num.unwrap());
            }

            saved.objectID = obj->m_objectID;
            saved.trigger = obj->isTrigger();
            saved.dx = obj->getPositionX() - origin.x;
            saved.dy = obj->getPositionY() - origin.y;
            if (saved.trigger) {
                saved.beat = (line.timeAt(obj->getPositionX(), origin.y) - originTime) / beat;
                float seconds = obj->m_objectID == 1006
                    ? getNum(props, 45) + getNum(props, 46) + getNum(props, 47)
                    : getNum(props, 10);
                saved.length = seconds / beat;
            }
            saved.data = write(props);
            saved.data.pop_back(); // the ; is added again when placing
            preset.objects.push_back(std::move(saved));
        }
        preset.groups.assign(groups.begin(), groups.end());
        return Ok(std::move(preset));
    }

    Result<int> placeUserPreset(EditorUI* ui, UserPreset const& preset, Values const& values, Timing const& timing) {
        auto layer = ui->m_editorLayer;
        if (timing.bpm < 1.f) return Err("Enter your song's BPM first");
        if (preset.objects.empty()) return Err("This preset is empty");

        auto center = viewCenter(ui);
        center.y = std::round(center.y / 30.f) * 30.f + 15.f;
        Timeline line(layer, center);
        float start = startTime(layer, line, center, timing);
        float beat = 60.f / timing.bpm;
        float stretch = values.num("stretch");
        // Same number of beats, at this song's speed
        float scale = preset.bpm / timing.bpm * stretch;
        int repeat = std::clamp(static_cast<int>(std::round(values.num("repeat"))), 1, 32);

        if (preset.objects.size() * repeat > 10000) return Err("That's too many objects. Lower Repeat");

        std::unordered_set<int> used;
        std::vector<Pending> pending;
        for (int i = 0; i < repeat; i++) {
            float copyStart = start + i * values.num("gap") * beat;
            float copyX = line.xAt(copyStart);

            // Fresh groups for every copy, so copies never control each other
            std::map<int, int> remap;
            for (int group : preset.groups) {
                int free = layer->getNextFreeGroupID(used);
                if (free < 1 || free > 9999) return Err("Not enough free groups left");
                used.insert(free);
                remap[group] = free;
            }

            for (auto const& obj : preset.objects) {
                Pending item;
                item.props = parse(obj.data);
                remapGroups(item.props, remap);
                if (obj.trigger) {
                    // Length, pulse in/hold/out, and spawn delay
                    for (int key : {10, 45, 46, 47, 63}) {
                        if (auto it = item.props.find(key); it != item.props.end()) {
                            it->second = f(getNum(item.props, key) * scale);
                        }
                    }
                    item.pos = CCPoint{line.xAt(std::max(0.f, copyStart + obj.beat * stretch * beat)), center.y + obj.dy};
                }
                else {
                    item.pos = CCPoint{copyX + obj.dx, center.y + obj.dy};
                }
                pending.push_back(std::move(item));
            }
        }
        return createAll(ui, pending);
    }
}
