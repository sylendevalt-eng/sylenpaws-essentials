#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

// A smooth curve through points, with evenly spaced stops. Nothing in here touches the game.
namespace sylen::path {
    struct Point {
        float x = 0.f, y = 0.f;
    };

    struct Stop {
        Point at;
        float angle = 0.f; // degrees, counterclockwise
    };

    inline float distance(Point a, Point b) { return std::hypot(b.x - a.x, b.y - a.y); }

    inline std::vector<Point> line(std::vector<Point> points, bool smooth) {
        // Two points in the same place would make the curve fall apart
        std::vector<Point> p;
        for (auto point : points) if (p.empty() || distance(p.back(), point) > .01f) p.push_back(point);
        if (p.size() < 3 || !smooth) return p;
        std::vector<Point> out;
        for (size_t i = 0; i + 1 < p.size(); i++) {
            auto a = i ? p[i - 1] : Point {2 * p[0].x - p[1].x, 2 * p[0].y - p[1].y};
            auto b = p[i], c = p[i + 1];
            auto d = i + 2 < p.size() ? p[i + 2] : Point {2 * c.x - b.x, 2 * c.y - b.y};
            // Centripetal Catmull-Rom: goes through every point without loops between them
            float t1 = std::sqrt(distance(a, b)), t2 = t1 + std::sqrt(distance(b, c)), t3 = t2 + std::sqrt(distance(c, d));
            int pieces = std::clamp(static_cast<int>(distance(b, c) / 3.f), 8, 200);
            for (int n = 0; n < pieces; n++) {
                float t = t1 + (t2 - t1) * n / pieces;
                auto mix = [](Point u, Point v, float from, float to, float t) {
                    float k = (t - from) / (to - from);
                    return Point {u.x + (v.x - u.x) * k, u.y + (v.y - u.y) * k};
                };
                auto ab = mix(a, b, 0.f, t1, t), bc = mix(b, c, t1, t2, t), cd = mix(c, d, t2, t3, t);
                out.push_back(mix(mix(ab, bc, 0.f, t2, t), mix(bc, cd, t1, t3, t), t1, t2, t));
            }
        }
        out.push_back(p.back());
        return out;
    }

    inline std::vector<Stop> spread(std::vector<Point> const& line, int count) {
        std::vector<Stop> out;
        if (line.empty() || count < 1) return out;
        std::vector<float> lengths {0.f};
        for (size_t i = 1; i < line.size(); i++) lengths.push_back(lengths.back() + distance(line[i - 1], line[i]));
        size_t piece = 1;
        for (int n = 0; n < count; n++) {
            if (line.size() < 2) {
                out.push_back({line[0], 0.f});
                continue;
            }
            float want = count == 1 ? lengths.back() / 2.f : lengths.back() * n / (count - 1);
            while (piece + 1 < line.size() && lengths[piece] < want) piece++;
            auto a = line[piece - 1], b = line[piece];
            float length = lengths[piece] - lengths[piece - 1];
            float part = length > 0.f ? std::clamp((want - lengths[piece - 1]) / length, 0.f, 1.f) : 0.f;
            float angle = std::atan2(b.y - a.y, b.x - a.x) * 180.f / std::numbers::pi_v<float>;
            out.push_back({{a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part}, angle});
        }
        return out;
    }

    // Turns a point around the middle, counterclockwise
    inline Point turned(Point p, float angle) {
        float r = angle * std::numbers::pi_v<float> / 180.f;
        return {p.x * std::cos(r) - p.y * std::sin(r), p.x * std::sin(r) + p.y * std::cos(r)};
    }
}
