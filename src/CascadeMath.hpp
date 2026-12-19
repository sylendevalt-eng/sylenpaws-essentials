#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numeric>
#include <vector>

// How a cascade is cut into pieces, and which piece goes when. Nothing in here touches the game,
// so tests/ can run it.
namespace sylen::cascade {
    enum class Split { Columns, Rows, Linked, Single };
    enum class Order { Right, Left, Up, Down, Outward, Inward, Random };

    inline constexpr std::array<char const*, 4> SPLITS {"Columns", "Rows", "Linked pieces", "Each object"};
    inline constexpr std::array<char const*, 7> ORDERS {
        "Left to right", "Right to left", "Bottom to top", "Top to bottom", "From the middle", "To the middle", "Random"
    };

    struct Thing {
        float x = 0.f, y = 0.f;
        int link = 0; // 0 = not linked to anything
    };

    // Which things belong together. "wide" is in units and only counts for columns and rows.
    inline std::vector<std::vector<size_t>> cut(std::vector<Thing> const& things, Split how, float wide) {
        wide = std::isfinite(wide) ? std::max(wide, 1.f) : 30.f;
        std::map<long long, std::vector<size_t>> pieces;
        long long alone = 1ll << 40;
        for (size_t i = 0; i < things.size(); i++) {
            auto const& t = things[i];
            long long key = alone + static_cast<long long>(i);
            // A hair extra, so something exactly on an edge always falls on the same side
            if (how == Split::Columns) key = std::llround(std::floor((t.x + .01) / wide));
            else if (how == Split::Rows) key = std::llround(std::floor((t.y + .01) / wide));
            else if (how == Split::Linked && t.link > 0) key = t.link;
            pieces[key].push_back(i);
        }
        std::vector<std::vector<size_t>> out;
        for (auto& [key, piece] : pieces) out.push_back(std::move(piece));
        return out;
    }

    struct Spot {
        float x = 0.f, y = 0.f;
    };

    // For every piece how many steps it waits, starting at 0. Pieces that are just as far along
    // go at the same time, like both sides when it starts in the middle.
    inline std::vector<int> steps(std::vector<Spot> const& spots, Order order, uint32_t seed) {
        std::vector<int> out(spots.size());
        if (spots.empty()) return out;
        std::vector<size_t> line(spots.size());
        std::iota(line.begin(), line.end(), size_t(0));

        if (order == Order::Random) {
            // Written out, because the standard shuffle isn't the same on every compiler
            uint64_t state = seed * 0x9E3779B97F4A7C15ull + 1;
            for (size_t i = line.size() - 1; i > 0; i--) {
                state ^= state << 13, state ^= state >> 7, state ^= state << 17;
                std::swap(line[i], line[state % (i + 1)]);
            }
            for (size_t i = 0; i < line.size(); i++) out[line[i]] = static_cast<int>(i);
            return out;
        }

        auto [left, right] = std::ranges::minmax(spots, {}, &Spot::x);
        auto [low, high] = std::ranges::minmax(spots, {}, &Spot::y);
        float middleX = (left.x + right.x) / 2.f, middleY = (low.y + high.y) / 2.f;
        auto place = [&](size_t i) {
            auto const& s = spots[i];
            switch (order) {
                case Order::Left: return -s.x;
                case Order::Up: return s.y;
                case Order::Down: return -s.y;
                case Order::Outward: return std::hypot(s.x - middleX, s.y - middleY);
                case Order::Inward: return -std::hypot(s.x - middleX, s.y - middleY);
                default: return s.x;
            }
        };
        std::ranges::stable_sort(line, {}, place);
        int step = 0;
        float from = place(line[0]);
        for (size_t i : line) {
            float at = place(i);
            if (at - from > 2.f) step++, from = at;
            out[i] = step;
        }
        return out;
    }

    // Keeps triggers from lying on top of each other: the lowest row with room at this spot
    class Rows {
        std::map<int, std::vector<float>> m_rows;

    public:
        int take(float x) {
            for (int row = 0;; row++) {
                auto& used = m_rows[row];
                if (std::ranges::any_of(used, [x](float other) { return std::abs(other - x) < 28.f; })) continue;
                used.push_back(x);
                return row;
            }
        }
    };
}
