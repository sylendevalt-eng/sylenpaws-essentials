#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The level checker's rules. Nothing in here touches the game, so tests/ can run it on its own.
namespace sylen::check {
    enum class Kind { EmptyGroup, NeverRuns, Clash, Loop, Stacked };
    inline constexpr int KINDS = 5;

    struct Target {
        int group = 0;
        bool required = false; // the trigger does nothing without it
    };

    struct Item {
        int id = 0;
        float x = 0.f;
        float y = 0.f;
        std::vector<int> groups;

        // Only for triggers
        bool trigger = false;
        bool spawned = false; // "Spawn Trigger" is ticked
        bool touched = false; // "Touch Trigger" is ticked
        bool multi = false;
        std::vector<Target> targets;
        std::vector<int> remapped; // groups a spawn trigger swaps for others
        bool instantSpawn = false; // a spawn trigger with no delay
        int color = 0;             // the channel a color trigger changes
    };

    // A trigger's settings as the game has them
    struct Raw {
        int target = 0;
        int center = 0;
        int color = 0;
        bool pulseGroup = false;    // a pulse on a group instead of a color
        bool byControl = false;     // "target" is a control ID, not a group
        bool followsPlayer = false; // a player takes the place of the second group
        float spawnDelay = 0.f;
        float delayRange = 0.f;
        std::vector<int> remap;
        std::vector<int> chances; // the groups a random or sequence trigger picks from
    };

    // Works out which groups a trigger really uses
    inline void fill(Item& item, Raw const& raw) {
        if (!item.trigger) return;
        auto target = [&](bool required) { item.targets.push_back({raw.target, required}); };
        auto second = [&] {
            if (raw.center > 0 && !raw.followsPlayer) item.targets.push_back({raw.center, false});
        };
        switch (item.id) {
            case 899: item.color = raw.color; break;
            case 1006: if (raw.pulseGroup) target(true); break;
            case 1616: if (!raw.byControl) target(true); break;
            case 901: case 1007: case 1049: case 1585: case 1814:
                target(true);
                break;
            case 1346: case 1347: case 2067:
                target(true);
                second();
                break;
            // These can be useful without a group, for example just to count
            case 1595: case 1611: case 1811: case 1812: case 1815: case 1817:
            case 3006: case 3007: case 3008: case 3009: case 3010:
                target(false);
                break;
            case 1912:
                target(false);
                second();
                break;
            case 2068: case 3607:
                for (int group : raw.chances) item.targets.push_back({group, false});
                break;
            case 1268:
                target(true);
                item.remapped = raw.remap;
                item.instantSpawn = raw.spawnDelay <= 0.f && raw.delayRange <= 0.f;
                break;
            default: break;
        }
    }

    struct Problem {
        Kind kind;
        std::string text;
        std::vector<size_t> objects; // positions in the list that was checked
        float x = 0.f;
        float y = 0.f;
    };

    // Everything that's saved about an object. Only asked for when two objects look alike.
    using Settings = std::function<std::string(size_t)>;

    inline char const* nameOf(int id) {
        static std::unordered_map<int, char const*> const names {
            {899, "Color"}, {901, "Move"}, {1006, "Pulse"}, {1007, "Alpha"}, {1049, "Toggle"}, {1268, "Spawn"},
            {1346, "Rotate"}, {1347, "Follow"}, {1520, "Shake"}, {1585, "Animate"}, {1595, "Touch"}, {1611, "Count"},
            {1616, "Stop"}, {1811, "Instant count"}, {1812, "On death"}, {1814, "Follow player Y"},
            {1815, "Collision"}, {1817, "Pickup"}, {1912, "Random"}, {2067, "Scale"}, {2068, "Advanced random"},
            {3006, "Area move"}, {3007, "Area rotate"}, {3008, "Area scale"}, {3009, "Area fade"}, {3010, "Area tint"},
            {3016, "Advanced follow"}, {3607, "Sequence"},
        };
        auto found = names.find(id);
        return found == names.end() ? nullptr : found->second;
    }

    inline std::string describe(Item const& item) {
        if (auto name = nameOf(item.id)) return std::string(name) + " trigger";
        return (item.trigger ? "Trigger " : "Object ") + std::to_string(item.id);
    }

    // The same settings without the parts that don't matter in the game: the editor layers, the
    // link between objects, and when asked, the position.
    inline std::string tidy(std::string const& saved, bool position) {
        std::string out;
        size_t at = 0;
        while (at < saved.size()) {
            size_t middle = saved.find(',', at);
            if (middle == std::string::npos) break;
            size_t end = saved.find(',', middle + 1);
            if (end == std::string::npos) end = saved.size();
            auto key = saved.substr(at, middle - at);
            bool skip = key == "20" || key == "61" || key == "108" || (!position && (key == "2" || key == "3"));
            if (!skip) out += saved.substr(at, end - at) + ",";
            at = end + 1;
        }
        return out;
    }

    inline std::vector<Problem> run(std::vector<Item> const& items, Settings const& settings) {
        std::vector<Problem> problems;
        auto add = [&](Kind kind, std::string text, std::vector<size_t> objects) {
            auto const& first = items[objects.front()];
            problems.push_back({kind, std::move(text), std::move(objects), first.x, first.y});
        };

        std::unordered_set<int> used, remapped;
        for (auto const& item : items) {
            used.insert(item.groups.begin(), item.groups.end());
            remapped.insert(item.remapped.begin(), item.remapped.end());
        }

        // 1. Triggers that point at nothing. A remapped group is empty on purpose.
        for (size_t i = 0; i < items.size(); i++) {
            auto const& item = items[i];
            if (!item.trigger) continue;
            std::vector<int> empty;
            bool missing = false;
            for (auto const& target : item.targets) {
                if (target.group == 0) missing |= target.required;
                else if (target.group > 0 && !used.contains(target.group) && !remapped.contains(target.group)) {
                    if (std::ranges::find(empty, target.group) == empty.end()) empty.push_back(target.group);
                }
            }
            if (!empty.empty()) {
                std::string list;
                for (size_t n = 0; n < empty.size() && n < 3; n++) list += (n ? ", " : "") + std::to_string(empty[n]);
                if (empty.size() > 3) list += "...";
                add(Kind::EmptyGroup, describe(item) + ": group " + list + " is empty", {i});
            }
            else if (missing) add(Kind::EmptyGroup, describe(item) + " has no group set", {i});
        }

        // 2. Waiting to be spawned, but without a group nothing can spawn it
        for (size_t i = 0; i < items.size(); i++) {
            auto const& item = items[i];
            if (item.trigger && item.spawned && !item.touched && item.groups.empty()) {
                add(Kind::NeverRuns, describe(item) + " needs a group to be spawned", {i});
            }
        }

        // 3. Different triggers changing the same thing at the same moment. Which one wins is up to
        // luck. Ones with groups are left out, as they could be toggled, moved or spawned.
        std::map<std::pair<int, int>, std::vector<size_t>> sameThing;
        for (size_t i = 0; i < items.size(); i++) {
            auto const& item = items[i];
            if (!item.trigger || item.spawned || item.touched || !item.groups.empty()) continue;
            if (item.id == 899 && item.color > 0) sameThing[{item.id, item.color}].push_back(i);
            else if ((item.id == 1007 || item.id == 1049) && !item.targets.empty() && item.targets[0].group > 0) {
                sameThing[{item.id, item.targets[0].group}].push_back(i);
            }
        }
        for (auto& [thing, list] : sameThing) {
            std::ranges::stable_sort(list, {}, [&](size_t i) { return items[i].x; });
            for (size_t from = 0; from < list.size();) {
                size_t to = from + 1;
                while (to < list.size() && items[list[to]].x - items[list[from]].x < .1f) to++;
                if (to - from > 1) {
                    auto first = tidy(settings(list[from]), false);
                    bool differ = false;
                    for (size_t n = from + 1; n < to && !differ; n++) differ = tidy(settings(list[n]), false) != first;
                    if (differ) {
                        add(
                            Kind::Clash,
                            std::to_string(to - from) + " " + nameOf(thing.first) + " triggers on " +
                                (thing.first == 899 ? "color " : "group ") + std::to_string(thing.second) + " at once",
                            {list.begin() + from, list.begin() + to}
                        );
                    }
                }
                from = to;
            }
        }

        // 4. Spawn triggers that set each other off forever without any delay
        std::unordered_map<int, std::vector<size_t>> inGroup;
        for (size_t i = 0; i < items.size(); i++) {
            auto const& item = items[i];
            if (!item.instantSpawn || !item.spawned || !item.multi || !item.remapped.empty() || item.targets.empty()) continue;
            if (remapped.contains(item.targets[0].group)) continue;
            for (int group : item.groups) inGroup[group].push_back(i);
        }
        std::unordered_map<size_t, int> state; // 1 = being followed, 2 = done
        std::vector<size_t> starts;
        for (auto const& [group, list] : inGroup) starts.insert(starts.end(), list.begin(), list.end());
        std::ranges::sort(starts);
        for (size_t start : starts) {
            if (state[start]) continue;
            std::vector<std::pair<size_t, size_t>> path {{start, 0}};
            state[start] = 1;
            while (!path.empty()) {
                auto& [now, next] = path.back();
                auto found = inGroup.find(items[now].targets[0].group);
                if (found == inGroup.end() || next >= found->second.size()) {
                    state[now] = 2;
                    path.pop_back();
                    continue;
                }
                size_t to = found->second[next++];
                if (state[to] == 0) {
                    state[to] = 1;
                    path.push_back({to, 0});
                }
                else if (state[to] == 1) {
                    std::vector<size_t> loop;
                    for (size_t n = path.size(); n-- > 0;) {
                        loop.insert(loop.begin(), path[n].first);
                        if (path[n].first == to) break;
                    }
                    add(
                        Kind::Loop,
                        loop.size() == 1 ? "Spawn trigger spawns itself with no delay"
                                         : std::to_string(loop.size()) + " Spawn triggers loop with no delay",
                        loop
                    );
                }
            }
        }

        // 5. Exact copies in exactly the same place
        std::map<std::tuple<int, float, float>, std::vector<size_t>> places;
        std::map<std::pair<float, float>, size_t> crowd; // everything in one spot, also other objects
        for (size_t i = 0; i < items.size(); i++) {
            if (std::isfinite(items[i].x) && std::isfinite(items[i].y)) {
                places[{items[i].id, items[i].x, items[i].y}].push_back(i);
                crowd[{items[i].x, items[i].y}]++;
            }
        }
        for (auto const& [place, list] : places) {
            if (list.size() < 2) continue;
            std::map<std::string, std::vector<size_t>> same;
            for (size_t i : list) same[tidy(settings(i), true)].push_back(i);
            for (auto const& [text, copies] : same) {
                if (copies.size() < 2) continue;
                // Say so when there's more there, or it looks like the different ones are meant
                size_t others = crowd[{items[copies[0]].x, items[copies[0]].y}] - copies.size();
                add(
                    Kind::Stacked,
                    describe(items[copies[0]]) + ": " + std::to_string(copies.size()) + " exact copies"
                        + (others ? ", " + std::to_string(others) + " different" : ""),
                    copies
                );
            }
        }

        std::ranges::stable_sort(problems, [](Problem const& a, Problem const& b) {
            return std::tie(a.kind, a.x) < std::tie(b.kind, b.x);
        });
        return problems;
    }
}
