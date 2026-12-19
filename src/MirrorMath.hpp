#pragma once

#include <cmath>

// The rules of symmetry mode. Nothing in here touches the game, so tests/ can run it.
namespace sylen::mirror {
    struct Axis {
        bool upDown = false; // off: left and right
        float at = 0.f;
        bool operator==(Axis const&) const = default;
    };

    struct Pose {
        float x = 0.f, y = 0.f;
        float turnX = 0.f, turnY = 0.f; // these differ when something is skewed
        float sizeX = 1.f, sizeY = 1.f;
        bool flipX = false, flipY = false;
    };

    inline Pose flipped(Pose p, Axis axis) {
        if (axis.upDown) {
            p.y = 2.f * axis.at - p.y;
            p.flipY = !p.flipY;
        }
        else {
            p.x = 2.f * axis.at - p.x;
            p.flipX = !p.flipX;
        }
        p.turnX = -p.turnX;
        p.turnY = -p.turnY;
        return p;
    }

    inline bool sameTurn(float a, float b) {
        return std::abs(std::remainder(a - b, 360.f)) < .05f;
    }

    inline bool same(Pose const& a, Pose const& b) {
        return std::abs(a.x - b.x) < .05f && std::abs(a.y - b.y) < .05f && sameTurn(a.turnX, b.turnX) && sameTurn(a.turnY, b.turnY)
            && std::abs(a.sizeX - b.sizeX) < .002f && std::abs(a.sizeY - b.sizeY) < .002f && a.flipX == b.flipX && a.flipY == b.flipY;
    }

    // Half a turn with both flips looks the same, and so do squares and many others without any flip.
    // For finding a counterpart that was built by hand, only the place and the size count.
    inline bool looksLike(Pose const& a, Pose const& b) {
        return std::abs(a.x - b.x) < .5f && std::abs(a.y - b.y) < .5f && std::abs(a.sizeX - b.sizeX) < .01f
            && std::abs(a.sizeY - b.sizeY) < .01f;
    }

    // On the line itself something is its own mirror image
    inline bool onLine(Pose const& p, Axis axis) {
        return std::abs((axis.upDown ? p.y : p.x) - axis.at) < .5f;
    }

    enum class Change { None, First, Second, Both };

    inline Change whatChanged(Pose const& oldA, Pose const& a, Pose const& oldB, Pose const& b) {
        bool first = !same(oldA, a), second = !same(oldB, b);
        return first && second ? Change::Both : first ? Change::First : second ? Change::Second : Change::None;
    }

    // Applies only what changed on one side to the other. Counterparts built by hand don't always
    // have the exact mirrored turn or flip, and this keeps their difference.
    inline Pose follow(Pose const& before, Pose const& after, Pose other, Axis axis) {
        float dx = after.x - before.x, dy = after.y - before.y;
        other.x += axis.upDown ? dx : -dx;
        other.y += axis.upDown ? -dy : dy;
        other.turnX -= after.turnX - before.turnX;
        other.turnY -= after.turnY - before.turnY;
        if (std::abs(before.sizeX) > .0001f) other.sizeX *= after.sizeX / before.sizeX;
        if (std::abs(before.sizeY) > .0001f) other.sizeY *= after.sizeY / before.sizeY;
        if (before.flipX != after.flipX) other.flipX = !other.flipX;
        if (before.flipY != after.flipY) other.flipY = !other.flipY;
        return other;
    }
}
