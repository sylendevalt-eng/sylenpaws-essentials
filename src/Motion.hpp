#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <vector>

// How a moving structure moves. Nothing in here touches the game, so tests/ can run it.
namespace sylen::motion {
    struct Range {
        float from = 0.f;
        float to = 0.f;
        bool operator==(Range const&) const = default;
    };

    enum class Start { Enter, Leave, Beat };
    enum class Unit { Beats, Bars, Seconds };

    struct Settings {
        Range x, y;               // like the move trigger: 10 is one block
        Range turn;               // degrees, clockwise
        Range size {1.f, 1.f};
        bool random = false;      // off: only "from" counts
        Start start = Start::Enter;
        float offset = 0.f;       // later, or earlier when it's below zero
        float bar = 1.f;          // for Start::Beat
        Unit unit = Unit::Beats;
        float length = 2.f;
        int easing = 3;
        float rate = 2.f;
        bool lands = true;        // ends where it was built instead of starting there
        bool back = false;
        int repeat = 1;           // 0 = forever
        bool snap = true;
        bool operator==(Settings const&) const = default;
    };

    // The values that were rolled for one structure
    struct Rolled {
        float x = 0.f, y = 0.f, turn = 0.f, size = 1.f;
        bool moves() const { return x != 0.f || y != 0.f; }
        bool turns() const { return turn != 0.f; }
        bool scales() const { return std::abs(size - 1.f) > .001f; }
        bool any() const { return moves() || turns() || scales(); }
    };

    // The same seed always gives the same values, so they stay put until you roll again
    inline Rolled roll(Settings const& s, uint32_t seed) {
        auto pick = [&](Range range, int which, float step) {
            if (!s.random) return range.from;
            uint64_t h = (uint64_t(seed) << 8 | unsigned(which)) * 0x9E3779B97F4A7C15ull;
            h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ull;
            h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
            double part = double((h ^ (h >> 31)) >> 11) / double(1ull << 53);
            float low = std::min(range.from, range.to), high = std::max(range.from, range.to);
            float value = static_cast<float>(low + (high - low) * part);
            return std::clamp(std::round(value / step) * step, low, high);
        };
        return {
            pick(s.x, 1, 1.f), pick(s.y, 2, 1.f), pick(s.turn, 3, 1.f), std::clamp(pick(s.size, 4, .01f), .05f, 20.f)
        };
    }

    // One movement: +1 goes the way you set, -1 goes back
    struct Leg {
        double at = 0.0; // seconds after the start
        int way = 1;
    };

    struct Plan {
        std::vector<Leg> legs;
        double length = 0.0; // of one leg
        bool forever = false; // the legs are one round, then it starts over
        int setup = 0; // how many legs it has to be moved back before it starts
        double total() const { return legs.size() * length; }
    };

    inline Plan plan(Settings const& s, double legSeconds) {
        Plan out;
        out.length = std::max(0.0, legSeconds);
        // Something without a length can't be repeated forever, that would freeze the game
        out.forever = s.repeat <= 0 && out.length >= .02;
        int rounds = std::clamp(s.repeat, 1, 100);
        // Landing over and over in one direction has no end to land on
        bool lands = s.lands && !(out.forever && !s.back);
        int count = out.forever ? (s.back ? 2 : 1) : s.back ? (lands ? rounds * 2 - 1 : rounds * 2) : rounds;
        int sum = 0;
        for (int i = 0; i < count; i++) {
            int way = s.back && i % 2 ? -1 : 1;
            out.legs.push_back({i * out.length, way});
            sum += way;
        }
        if (lands) out.setup = out.forever ? 1 : sum;
        return out;
    }

    // The game's easings. Every one starts at 0 and ends at 1.
    inline float ease(int kind, float rate, float t) {
        constexpr float PI = std::numbers::pi_v<float>;
        t = std::clamp(t, 0.f, 1.f);
        if (t <= 0.f || t >= 1.f) return t;
        rate = std::max(rate, .1f);
        auto bounce = [](float t) {
            if (t < 1 / 2.75f) return 7.5625f * t * t;
            if (t < 2 / 2.75f) { t -= 1.5f / 2.75f; return 7.5625f * t * t + .75f; }
            if (t < 2.5f / 2.75f) { t -= 2.25f / 2.75f; return 7.5625f * t * t + .9375f; }
            t -= 2.625f / 2.75f;
            return 7.5625f * t * t + .984375f;
        };
        switch (kind) {
            case 1: return t < .5f ? .5f * std::pow(t * 2, rate) : 1 - .5f * std::pow(2 - t * 2, rate);
            case 2: return std::pow(t, rate);
            case 3: return std::pow(t, 1 / rate);
            case 4: case 5: case 6: {
                float p = std::max(rate, .1f);
                if (kind == 5) return -std::pow(2.f, 10 * (t - 1)) * std::sin((t - 1 - p / 4) * 2 * PI / p);
                if (kind == 6) return std::pow(2.f, -10 * t) * std::sin((t - p / 4) * 2 * PI / p) + 1;
                float u = t * 2 - 1;
                if (u < 0) return -.5f * std::pow(2.f, 10 * u) * std::sin((u - p / 4) * 2 * PI / p);
                return std::pow(2.f, -10 * u) * std::sin((u - p / 4) * 2 * PI / p) * .5f + 1;
            }
            case 7: return t < .5f ? (1 - bounce(1 - t * 2)) * .5f : bounce(t * 2 - 1) * .5f + .5f;
            case 8: return 1 - bounce(1 - t);
            case 9: return bounce(t);
            case 10: return t < .5f ? .5f * std::pow(2.f, 10 * (t * 2 - 1)) : .5f * (2 - std::pow(2.f, -10 * (t * 2 - 1)));
            case 11: return std::pow(2.f, 10 * (t - 1)) - .001f;
            case 12: return 1 - std::pow(2.f, -10 * t);
            case 13: return .5f - .5f * std::cos(PI * t);
            case 14: return 1 - std::cos(t * PI / 2);
            case 15: return std::sin(t * PI / 2);
            case 16: {
                float o = 1.70158f * 1.525f, u = t * 2;
                if (u < 1) return u * u * ((o + 1) * u - o) / 2;
                u -= 2;
                return u * u * ((o + 1) * u + o) / 2 + 1;
            }
            case 17: return t * t * (2.70158f * t - 1.70158f);
            case 18: t -= 1; return t * t * (2.70158f * t + 1.70158f) + 1;
            default: return t;
        }
    }

    inline constexpr std::array<char const*, 19> EASINGS {
        "None", "Ease in out", "Ease in", "Ease out", "Elastic in out", "Elastic in", "Elastic out", "Bounce in out",
        "Bounce in", "Bounce out", "Expo in out", "Expo in", "Expo out", "Sine in out", "Sine in", "Sine out",
        "Back in out", "Back in", "Back out"
    };

    // Where the structure is compared to how it was built, in units
    struct Pose {
        float x = 0.f, y = 0.f, turn = 0.f, size = 1.f;
    };

    inline constexpr float UNITS = 3.f; // 10 in the move trigger is a block, which is 30 units

    inline Pose poseAt(Plan const& plan, Settings const& s, Rolled const& rolled, double time) {
        double steps = -plan.setup;
        float size = std::pow(rolled.size, static_cast<float>(-plan.setup));
        double round = plan.total();
        double rounds = 0.0;
        if (plan.forever && round > 0.0 && time > 0.0) {
            rounds = std::floor(time / round);
            time -= rounds * round;
            int sum = 0;
            for (auto const& leg : plan.legs) sum += leg.way;
            steps += rounds * sum;
            size *= std::pow(rolled.size, static_cast<float>(rounds * sum));
        }
        for (auto const& leg : plan.legs) {
            if (time < leg.at) break;
            float part = plan.length > 0.0 ? static_cast<float>((time - leg.at) / plan.length) : 1.f;
            part = ease(s.easing, s.rate, part);
            steps += leg.way * part;
            // The scale trigger goes evenly from what it is to what it becomes
            float to = leg.way > 0 ? rolled.size : 1.f / rolled.size;
            size *= 1.f + (to - 1.f) * part;
        }
        auto n = static_cast<float>(steps);
        return {rolled.x * UNITS * n, rolled.y * UNITS * n, rolled.turn * n, size};
    }

    // Coming in and going out are separate movements, and the game adds them up
    inline Pose both(Pose const& a, Pose const& b) {
        return {a.x + b.x, a.y + b.y, a.turn + b.turn, a.size * b.size};
    }

    // Back to where it came from, when it's about to leave
    inline Settings opposite(Settings s) {
        for (auto range : {&s.x, &s.y, &s.turn}) *range = {-range->from, -range->to};
        for (float* size : {&s.size.from, &s.size.to}) *size = 1.f / std::clamp(*size, .05f, 20.f);
        s.start = Start::Leave;
        s.offset = -(s.unit == Unit::Seconds ? 1.f : s.unit == Unit::Bars ? .5f : 2.f);
        s.lands = false;
        s.back = false;
        s.repeat = 1;
        // What eases out on the way in, eases in on the way out
        switch (s.easing) {
            case 3: case 6: case 9: case 12: case 15: case 18: s.easing -= 1; break;
            default: break;
        }
        return s;
    }

    // How far the player is when the left edge of something comes into view, or starts to leave it.
    // The camera keeps the player 75 units left of the middle.
    inline float playerWhenEntering(float left, float screen) { return left - screen / 2.f - 75.f; }
    inline float playerWhenLeaving(float left, float screen) { return left + screen / 2.f - 75.f; }

    // Before it starts, a structure jumps to where it comes from. That should happen out of sight.
    inline float playerForSetup(float left, float right, float moved, float screen) {
        // To the right or far enough to the left, the jump ends off screen too
        bool hidden = moved >= 0.f || right + moved <= left - screen;
        return playerWhenEntering(hidden ? left : left + moved, screen) - 30.f;
    }
}
