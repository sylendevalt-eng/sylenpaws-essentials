// Run with: clang++ -std=c++23 -fsanitize=address,undefined tests/print.cpp -o print && ./print
#include "../src/LevelPrint.hpp"

#include <cstdio>
#include <random>

int passed = 0, failed = 0;
void check(bool ok, char const* what) {
    ok ? passed++ : failed++;
    if (!ok) printf("FAILED %s\n", what);
}

int main() {
    using sylen::LevelPrint;
    std::mt19937 rng(4);
    std::string const head = "kA13,0,kS38,1_2";
    auto write = [&](std::vector<std::string> const& objects, bool numbers) {
        std::string text = head + ";";
        for (auto const& object : objects) {
            text += object;
            if (numbers) text += ",155," + std::to_string(rng() % 600) + ",156," + std::to_string(rng() % 600);
            text += ";";
        }
        return text;
    };
    for (int round = 0; round < 300; round++) {
        std::vector<std::string> objects;
        int n = 2 + rng() % 400;
        for (int i = 0; i < n; i++) {
            objects.push_back("1," + std::to_string(1 + rng() % 9) + ",2," + std::to_string(rng() % 60 * 15) + ",3," + std::to_string(rng() % 9 * 15) + ",21,1004");
        }
        LevelPrint before(write(objects, true));
        auto shuffled = objects;
        std::ranges::shuffle(shuffled, rng);
        LevelPrint after(write(shuffled, true));
        check(before == after && !before.notIn(after) && before.sameSettings(after), "another order isn't an edit");

        auto edited = shuffled;
        edited[rng() % n] += ",32,1.5";
        LevelPrint scaled(write(edited, true));
        check(scaled != before && scaled.notIn(before) == 1 && before.notIn(scaled) == 1, "a changed object is an edit");
        auto more = shuffled;
        more.push_back(more[0]);
        LevelPrint copied(write(more, true));
        check(copied != before && copied.notIn(before) == 1 && before.notIn(copied) == 0, "an exact copy is an edit too");
        more.resize(n - 1);
        check(LevelPrint(write(more, true)) != before, "deleting is an edit");
    }
    check(LevelPrint("a;1,1,2,15;") != LevelPrint("b;1,1,2,15;"), "level settings");
    check(LevelPrint("a;1,1,2,155;") != LevelPrint("a;1,1,2,156;"), "only the number's name is skipped, not its value");
    check(LevelPrint("a;1,1,2,15;") != LevelPrint("a;1,12,15;") && LevelPrint("").empty(), "odd texts");
    check(LevelPrint("a;1,1,155;") == LevelPrint("a;1,1;"), "a cut off text");
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
