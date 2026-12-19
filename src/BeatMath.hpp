#pragma once

#include <cmath>
#include <vector>

// Where a song's beats land in the level. Nothing in here touches the game, so tests/ can run it.
namespace sylen {
    struct Tempo {
        float bpm = 0.f; // 0 until it's set
        float firstBeat = 0.f; // seconds into the song
        int perBar = 4;

        bool isSet() const { return bpm >= 10.f && bpm <= 999.f && std::isfinite(firstBeat); }
        double length() const { return 60.0 / bpm; }
    };

    struct Beat {
        float x = 0.f;
        int bar = 0; // counts from 1. 0 or less is before the first beat
        bool start = false; // the first beat of its bar
    };

    // Every beat from the start of the level to "end". The song can start partway through (offset),
    // and speed portals change how far apart beats are, which is what xAt takes care of.
    template <class F>
    std::vector<Beat> beatsUntil(Tempo const& tempo, double songOffset, float end, F xAt, int most = 6000) {
        std::vector<Beat> out;
        if (!tempo.isSet() || tempo.perBar < 1) return out;
        double length = tempo.length();
        int beat = static_cast<int>(std::ceil((songOffset - tempo.firstBeat) / length - 1e-6));
        for (int i = 0; i < most; i++, beat++) {
            double time = tempo.firstBeat + beat * length - songOffset;
            float x = xAt(static_cast<float>(std::max(0.0, time)));
            if (!std::isfinite(x)) break;
            int bar = static_cast<int>(std::floor(double(beat) / tempo.perBar));
            out.push_back({x, bar + 1, beat == bar * tempo.perBar});
            if (x > end) break;
        }
        return out;
    }

    // How many bars to skip so things this far apart don't overlap: 1, 2, 4, 8 and so on
    inline int barsPerLabel(float barWidth, float needed) {
        int step = 1;
        while (barWidth * step < needed && step < 1024) step *= 2;
        return step;
    }
}
