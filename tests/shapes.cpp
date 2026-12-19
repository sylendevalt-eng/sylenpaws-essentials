// Run with: clang++ -std=c++23 -fsanitize=address,undefined tests/shapes.cpp -o shapes && ./shapes
#include "../src/MirrorMath.hpp"
#include "../src/Motion.hpp"
#include "../src/PathMath.hpp"

#include <cstdio>
#include <random>

int passed = 0, failed = 0;
void check(bool ok, std::string const& what) {
    ok ? passed++ : failed++;
    if (!ok) printf("FAILED %s\n", what.c_str());
}
bool close(float a, float b, float by = .01f) { return std::abs(a - b) < by; }

void motionTests() {
    using namespace sylen::motion;
    std::mt19937 rng(3);
    auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    for (int i = 0; i < 19; i++) {
        check(ease(i, 2, 0) == 0 && ease(i, 2, 1) == 1, std::string("easing ends ") + EASINGS[i]);
        float before = 0.f;
        bool smooth = true;
        for (int n = 1; n <= 1000; n++) {
            float now = ease(i, 2, n / 1000.f);
            smooth &= std::isfinite(now) && std::abs(now - before) < .08f;
            before = now;
        }
        check(smooth, std::string("easing jumps ") + EASINGS[i]);
    }
    for (int round = 0; round < 4000; round++) {
        Settings s;
        s.random = round % 2;
        s.x = {std::round(any(-300, 300)), std::round(any(-300, 300))};
        s.y = {std::round(any(-100, 100)), std::round(any(-100, 100))};
        s.turn = {std::round(any(-360, 360)), std::round(any(-360, 360))};
        s.size = {any(.3f, 3), any(.3f, 3)};
        s.easing = round % 19;
        s.lands = rng() % 2;
        s.back = rng() % 2;
        s.repeat = rng() % 5;
        uint32_t seed = rng();
        auto r = roll(s, seed), again = roll(s, seed);
        auto name = "motion " + std::to_string(round);
        check(r.x == again.x && r.size == again.size, name + " same seed");
        auto within = [&](float v, Range range) { return v >= std::min(range.from, range.to) && v <= std::max(range.from, range.to); };
        check(within(r.x, s.x) && within(r.y, s.y) && within(r.turn, s.turn) && within(r.size, s.size), name + " in range");
        if (!s.random) check(r.x == s.x.from && r.turn == s.turn.from, name + " not random");

        auto p = plan(s, any(.1f, 3));
        auto home = [](Pose q) { return close(q.x, 0, .3f) && close(q.y, 0, .3f) && close(q.turn, 0, .1f) && close(q.size, 1, .01f); };
        auto begin = poseAt(p, s, r, -1), end = poseAt(p, s, r, p.total() + 1e-9);
        if (p.setup == 0) check(home(begin), name + " starts where it was built");
        if (!p.forever) {
            check(close(poseAt(p, s, r, 999).x, end.x, .3f), name + " stays put afterwards");
            if (s.lands) check(home(poseAt(p, s, r, 999)), name + " lands where it was built");
            if (!s.lands && s.back) check(home(poseAt(p, s, r, 999)), name + " comes back");
            if (!s.lands && !s.back) check(close(poseAt(p, s, r, 999).x, r.x * 3 * s.repeat, 1), name + " moves away");
        }
        else if (s.back) {
            check(close(poseAt(p, s, r, p.total() * 7.25).x, poseAt(p, s, r, p.total() * .25).x, 1.f), name + " repeats");
        }
        for (size_t i = 1; i < p.legs.size(); i++) check(close(p.legs[i].at - p.legs[i - 1].at, p.length, 1e-4f), name + " legs follow up");
    }
    // Random values use the whole range
    Settings s;
    s.random = true;
    s.x = {-100, 100};
    s.y = {20, 50};
    float low = 999, high = -999, sum = 0;
    for (uint32_t i = 0; i < 5000; i++) {
        auto r = roll(s, i);
        low = std::min(low, r.x), high = std::max(high, r.x), sum += r.x;
        check(r.y >= 20 && r.y <= 50 && r.x == std::round(r.x), "your example ranges");
    }
    check(low < -97 && high > 97 && std::abs(sum / 5000) < 4, "random is spread evenly");
    s.repeat = 0;
    check(!plan(s, 0).forever, "no endless loop without a length");
    s.lands = true, s.back = false;
    check(plan(s, 1).forever && plan(s, 1).setup == 0, "endless one way can't land");

    // Screen: 569 wide, the player 209.5 from its left side
    check(close(playerWhenEntering(1000, 569), 1000 - 359.5f) && close(playerWhenLeaving(1000, 569), 1209.5f), "screen edges");
    for (float moved : {-900.f, -600.f, -300.f, -30.f, 0.f, 300.f}) {
        float player = playerForSetup(1000, 1100, moved, 569), left = player - 209.5f, right = left + 569;
        bool builtHidden = 1000 >= right || 1100 <= left, movedHidden = 1000 + moved >= right || 1100 + moved <= left;
        check(builtHidden && movedHidden, "setup jump is out of sight " + std::to_string(moved));
    }
}

void mirrorTests() {
    using namespace sylen::mirror;
    std::mt19937 rng(5);
    auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    // Where a corner of the object really ends up. The game flips first, then turns clockwise.
    auto corner = [](Pose p, float cx, float cy) {
        cx *= p.sizeX * (p.flipX ? -1 : 1);
        cy *= p.sizeY * (p.flipY ? -1 : 1);
        float a = -p.turnX * std::numbers::pi_v<float> / 180;
        return std::pair {p.x + cx * std::cos(a) - cy * std::sin(a), p.y + cx * std::sin(a) + cy * std::cos(a)};
    };
    for (int i = 0; i < 3000; i++) {
        Axis axis {bool(i % 2), any(-500, 500)};
        float turn = any(-720, 720);
        Pose p {any(-900, 900), any(-900, 900), turn, turn, any(.2f, 3), any(.2f, 3), bool(rng() % 2), bool(rng() % 2)};
        auto q = flipped(p, axis);
        check(same(flipped(q, axis), p), "mirroring twice gives the same");
        float cx = any(-15, 15), cy = any(-15, 15);
        auto [ax, ay] = corner(p, cx, cy);
        auto [bx, by] = corner(q, cx, cy);
        check(axis.upDown ? close(ax, bx, .05f) && close(ay + by, 2 * axis.at, .05f) : close(ay, by, .05f) && close(ax + bx, 2 * axis.at, .05f), "every corner is mirrored");

        // Changing one side and following has to give the mirror image again
        auto after = p;
        after.x += any(-90, 90), after.y += any(-90, 90);
        float more = any(-180, 180);
        after.turnX += more, after.turnY += more, after.sizeX *= 1.5f;
        if (i % 3 == 0) after.flipX = !after.flipX;
        check(same(follow(p, after, q, axis), flipped(after, axis)), "the other side follows");
        check(whatChanged(p, after, q, q) == Change::First && whatChanged(p, p, q, after) == Change::Second && whatChanged(p, p, q, q) == Change::None, "who changed");
    }
    check(onLine({100, 5}, {false, 100.2f}) && !onLine({101, 5}, {false, 100}), "on the line");
    check(same({0, 0, 370, 370}, {0, 0, 10, 10}), "a full turn is nothing");
}

void pathTests() {
    using namespace sylen::path;
    auto straight = spread(line({{0, 0}, {300, 0}}, true), 4);
    check(straight.size() == 4 && close(straight[1].at.x, 100) && close(straight[3].at.x, 300) && straight[2].angle == 0, "straight line");
    check(close(spread(line({{0, 0}, {300, 0}}, true), 1)[0].at.x, 150), "one object goes in the middle");
    check(spread({}, 5).empty() && spread(line({{5, 5}}, true), 3).size() == 3, "no line yet");
    check(line({{5, 5}, {5, 5}, {5, 5}}, true).size() == 1, "clicks in one place");
    std::mt19937 rng(9);
    auto any = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    for (int i = 0; i < 600; i++) {
        std::vector<Point> points;
        int n = 2 + rng() % 8;
        for (int k = 0; k < n; k++) points.push_back({any(0, 1500), any(0, 600)});
        bool smooth = i % 4;
        auto curve = line(points, smooth);
        bool through = true, solid = true;
        for (auto p : points) {
            float nearest = 1e9f;
            for (auto q : curve) nearest = std::min(nearest, distance(p, q));
            through &= nearest < .1f;
        }
        for (auto q : curve) solid &= std::isfinite(q.x) && std::isfinite(q.y);
        check(through && solid, "the curve goes through every point");
        int count = 2 + rng() % 60;
        auto stops = spread(curve, count);
        check(int(stops.size()) == count && distance(stops.front().at, points.front()) < .1f && distance(stops.back().at, points.back()) < .1f, "first and last are at the ends");
        // Along the curve every gap is the same, so straight gaps can only be shorter
        float total = 0.f;
        for (size_t k = 1; k < curve.size(); k++) total += distance(curve[k - 1], curve[k]);
        bool even = true;
        for (int k = 1; k < count; k++) even &= distance(stops[k - 1].at, stops[k].at) <= total / (count - 1) + .1f;
        check(even, "even gaps");
    }
    auto turn = turned({10, 0}, 90);
    check(close(turn.x, 0) && close(turn.y, 10), "turning");
}

int main() {
    motionTests();
    mirrorTests();
    pathTests();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
