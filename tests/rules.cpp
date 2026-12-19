// Run with: clang++ -std=c++23 -fsanitize=address,undefined tests/rules.cpp -o rules && ./rules
// Give it a file with a level's objects to check that level instead.
#include "../src/CheckRules.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>

using namespace sylen::check;

// Reads the game's own save format the way the mod reads the objects in the editor
struct Level {
    std::vector<Item> items;
    std::vector<std::string> saved;

    static std::vector<int> numbers(std::string const& text) {
        std::vector<int> out;
        std::stringstream stream(text);
        for (std::string part; std::getline(stream, part, '.');) out.push_back(std::atoi(part.c_str()));
        return out;
    }

    void add(std::string const& text) {
        std::map<int, std::string> v;
        std::stringstream stream(text);
        for (std::string key, value; std::getline(stream, key, ',') && std::getline(stream, value, ',');) v[std::atoi(key.c_str())] = value;
        auto num = [&](int key) { return v.contains(key) ? std::atof(v[key].c_str()) : 0.0; };
        Item item;
        item.id = num(1);
        if (!item.id) return;
        item.x = num(2);
        item.y = num(3);
        for (int g : numbers(v[57])) if (g > 0) item.groups.push_back(g);
        static std::vector<int> const triggers {
            899, 901, 1006, 1007, 1049, 1268, 1346, 1347, 1520, 1585, 1595, 1611, 1616, 1811, 1812, 1814, 1815, 1817, 1912,
            2067, 2068, 3006, 3007, 3008, 3009, 3010, 3016, 3607, 1913, 1914, 1916, 1917, 1934, 1935, 2015, 2062, 2066, 2903,
            2904, 2905, 2907, 2909, 2910, 2911, 2912, 2913, 2914, 2915, 2916, 2917, 2919, 2920, 2921, 2922, 2923, 3602, 3603, 3605,
        };
        item.trigger = std::ranges::find(triggers, item.id) != triggers.end();
        item.spawned = num(62);
        item.touched = num(11);
        item.multi = num(87);
        Raw raw;
        raw.target = num(51); raw.center = num(71); raw.pulseGroup = num(52) == 1; raw.byControl = num(535);
        raw.followsPlayer = num(138) || num(200) || num(100) || num(394); raw.spawnDelay = num(63); raw.delayRange = num(556);
        raw.color = num(23);
        auto remap = numbers(v[442]), chances = numbers(v[435]);
        raw.remap = remap;
        for (size_t i = 0; i < chances.size(); i += 2) raw.chances.push_back(chances[i]);
        fill(item, raw);
        items.push_back(item);
        saved.push_back(text);
    }
    std::vector<Problem> check() { return run(items, [this](size_t i) { return saved[i]; }); }
};

int failed = 0, passed = 0;
void expect(char const* name, std::vector<std::string> const& objects, std::vector<Kind> wanted) {
    Level level;
    for (auto const& o : objects) level.add(o);
    std::vector<Kind> got;
    for (auto const& p : level.check()) got.push_back(p.kind);
    if (got == wanted) { passed++; return; }
    failed++;
    printf("FAILED %s:", name);
    for (auto const& p : level.check()) printf(" [%s]", p.text.c_str());
    puts("");
}

int main(int argc, char** argv) {
    if (argc > 1) {
        Level level;
        std::ifstream file(argv[1]);
        for (std::string line; std::getline(file, line, ';');) level.add(line);
        auto start = std::chrono::steady_clock::now();
        auto problems = level.check();
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        int counts[KINDS] {};
        for (auto const& p : problems) counts[int(p.kind)]++;
        printf("%zu objects, %.0f ms | empty %d, never %d, clash %d, loop %d, stacked %d\n", level.items.size(), ms, counts[0], counts[1], counts[2], counts[3], counts[4]);
        int shown[KINDS] {};
        for (auto const& p : problems) if (shown[int(p.kind)]++ < 4) printf("   x=%.0f %s\n", p.x, p.text.c_str());
        return 0;
    }

    using enum Kind;
    std::string block = "1,1,2,15,3,15,57,12";
    expect("nothing", {}, {});
    expect("good move", {block, "1,901,2,30,3,100,51,12"}, {});
    expect("empty group", {block, "1,901,2,30,3,100,51,13"}, {EmptyGroup});
    expect("no group set", {"1,901,2,30,3,100"}, {EmptyGroup});
    expect("rotate without a center is fine", {block, "1,1346,2,30,3,100,51,12"}, {});
    expect("rotate around an empty center", {block, "1,1346,2,30,3,100,51,12,71,9"}, {EmptyGroup});
    expect("color pulse has no group", {"1,1006,2,30,3,100,51,4"}, {});
    expect("group pulse on an empty group", {"1,1006,2,30,3,100,51,4,52,1"}, {EmptyGroup});
    expect("remapped group is empty on purpose", {"1,1268,2,0,3,100,51,20,442,50.12", block, "1,901,2,30,3,100,51,50,62,1,57,20"}, {});
    expect("random picks an empty group", {block, "1,2068,2,30,3,0,435,12.50.77.50"}, {EmptyGroup});
    expect("stop by control ID", {"1,1616,2,30,3,0,51,5,535,1"}, {});
    expect("spawned without a group", {block, "1,901,2,30,3,100,51,12,62,1"}, {NeverRuns});
    expect("spawned with a group", {block, "1,901,2,30,3,100,51,12,62,1,57,5"}, {});
    expect("touched without a group", {block, "1,901,2,30,3,100,51,12,62,1,11,1"}, {});
    expect("two colors at once", {"1,899,2,30,3,0,23,5,7,255", "1,899,2,30,3,30,23,5,7,10"}, {Clash});
    expect("same color twice is harmless", {"1,899,2,30,3,0,23,5,7,255", "1,899,2,30,3,30,23,5,7,255"}, {});
    expect("different channels", {"1,899,2,30,3,0,23,5,7,255", "1,899,2,30,3,30,23,6,7,10"}, {});
    expect("different times", {"1,899,2,30,3,0,23,5,7,255", "1,899,2,33,3,30,23,5,7,10"}, {});
    expect("toggle on and off", {block, "1,1049,2,30,3,0,51,12,56,1", "1,1049,2,30,3,30,51,12"}, {Clash});
    expect("toggled clash is left alone", {block, "1,1049,2,30,3,0,51,12,56,1,57,3", "1,1049,2,30,3,30,51,12"}, {});
    expect("spawns itself", {"1,1268,2,30,3,0,51,5,57,5,62,1,87,1"}, {Loop});
    expect("loop with a delay", {"1,1268,2,30,3,0,51,5,57,5,62,1,87,1,63,0.1"}, {});
    expect("loop that only runs once", {"1,1268,2,30,3,0,51,5,57,5,62,1"}, {});
    expect("two spawn each other", {"1,1268,2,30,3,0,51,6,57,5,62,1,87,1", "1,1268,2,60,3,0,51,5,57,6,62,1,87,1"}, {Loop});
    expect("a chain isn't a loop", {"1,1268,2,30,3,0,51,6,57,5,62,1,87,1", "1,1268,2,60,3,0,51,7,57,6,62,1,87,1", "1,1,2,0,3,0,57,7"}, {});
    expect("one delay breaks the loop", {"1,1268,2,30,3,0,51,6,57,5,62,1,87,1", "1,1268,2,60,3,0,51,5,57,6,62,1,87,1,63,1"}, {});
    expect("copies", {"1,1,2,15,3,15", "1,1,2,15,3,15", "1,1,2,15,3,15"}, {Stacked});
    expect("a slightly smaller one is not a copy", {"1,1,2,15,3,15", "1,1,2,15,3,15,128,0.98,129,0.98"}, {});
    expect("another color is not a copy", {"1,1,2,15,3,15,21,1", "1,1,2,15,3,15,21,2"}, {});
    expect("turned is not a copy", {"1,1,2,15,3,15", "1,1,2,15,3,15,6,90"}, {});
    expect("in another group is not a copy", {"1,1,2,15,3,15,57,3", "1,1,2,15,3,15,57,4"}, {});
    expect("a hair to the side is not a copy", {"1,1,2,15,3,15", "1,1,2,15.01,3,15"}, {});
    expect("copies next to a smaller one", {"1,1,2,15,3,15", "1,1,2,15,3,15,128,0.98,129,0.98", "1,1,2,15,3,15"}, {Stacked});
    expect("copies on other editor layers", {"1,1,2,15,3,15,20,1", "1,1,2,15,3,15,20,4,61,2"}, {Stacked});
    expect("rotated copy", {"1,1,2,15,3,15", "1,1,2,15,3,15,6,90"}, {});
    expect("copy in another group", {"1,1,2,15,3,15,57,1", "1,1,2,15,3,15,57,2"}, {});
    expect("neighbors", {"1,1,2,15,3,15", "1,1,2,45,3,15"}, {});

    // Random levels, compared with slow and simple versions of the two harder rules
    std::mt19937 rng(7);
    auto pick = [&](int n) { return int(rng() % n); };
    for (int round = 0; round < 3000; round++) {
        Level level;
        int spawns = 1 + pick(7), blocks = pick(25);
        for (int i = 0; i < spawns; i++) {
            level.add("1,1268,2," + std::to_string(i * 30) + ",3,0,51," + std::to_string(1 + pick(6)) + ",57," + std::to_string(1 + pick(6)) + "." +
                std::to_string(1 + pick(6)) + ",62,1" + (pick(4) ? ",87,1" : "") + (pick(5) ? "" : ",63,0.5"));
        }
        for (int i = 0; i < blocks; i++) level.add("1,1,2," + std::to_string(pick(3) * 30) + ",3,0,6," + std::to_string(pick(2) * 90) + ",20," + std::to_string(pick(9)));
        auto problems = level.check();

        auto& items = level.items;
        size_t n = items.size();
        std::vector<std::vector<bool>> reach(n, std::vector<bool>(n));
        auto live = [&](Item const& i) { return i.id == 1268 && i.multi && i.instantSpawn; };
        for (size_t a = 0; a < n; a++) for (size_t b = 0; b < n; b++)
            reach[a][b] = live(items[a]) && live(items[b]) && std::ranges::find(items[b].groups, items[a].targets[0].group) != items[b].groups.end();
        for (size_t k = 0; k < n; k++) for (size_t a = 0; a < n; a++) for (size_t b = 0; b < n; b++) if (reach[a][k] && reach[k][b]) reach[a][b] = true;
        bool loop = false, found = false, valid = true;
        for (size_t a = 0; a < n; a++) loop |= reach[a][a];
        size_t extras = 0, wanted = 0;
        for (auto const& p : problems) {
            if (p.kind == Loop) { found = true; for (size_t o : p.objects) valid &= bool(reach[o][o]); }
            if (p.kind == Stacked) extras += p.objects.size() - 1;
        }
        for (size_t a = 0; a < n; a++) for (size_t b = 0; b < a; b++)
            if (items[a].id == 1 && items[b].id == 1 && tidy(level.saved[a], true) == tidy(level.saved[b], true)) { wanted++; break; }
        if (loop == found && valid && extras == wanted) passed++;
        else { failed++; printf("FAILED random level %d\n", round); }
    }
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
