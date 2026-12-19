// Run with: clang++ -std=c++23 -O2 tests/tempo.cpp -o tempo && ./tempo
// Give it raw mono 32-bit float samples at 44100 Hz to check a real song instead.
#include "../src/BeatMath.hpp"
#include "../src/Tempo.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <random>
#include <string>

using namespace sylen::tempo;

Onsets listen(std::vector<float> const& song, double rate, size_t piece = 4096) {
    Listener listener(rate);
    for (size_t i = 0; i < song.size(); i += piece) listener.hear(&song[i], std::min(piece, song.size() - i));
    return listener.finish();
}

// A simple made-up song: kicks, snares, hats, bass and chords
std::vector<float> make(double bpm, double first, double seconds, double rate, int style, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.f, 1.f);
    std::vector<float> out(static_cast<size_t>(seconds * rate));
    auto hit = [&](double at, double length, auto sound) {
        for (size_t i = std::max(0.0, std::ceil(at * rate)); i < out.size() && i < (at + length) * rate; i++) out[i] += sound(i / rate - at);
    };
    double beat = 60.0 / bpm, pi = std::numbers::pi;
    int k = 0;
    for (double t = first; t < seconds; t += beat, k++) {
        bool quiet = style == 2 && (k / 32) % 3 == 1; // a break without drums
        bool kick = style == 1 ? (k % 4 == 0 || k % 4 == 2) : true;
        if (kick && !quiet) hit(t, .15, [&](double x) { return .8 * std::sin(2 * pi * (50 * x + 8 * (1 - std::exp(-x * 30)))) * std::exp(-x * 18); });
        if (k % 2 == 1 && !quiet) hit(t, .12, [&](double x) { return .4 * noise(rng) * std::exp(-x * 25); });
        for (int h = 0; h < 2; h++) hit(t + h * beat / 2, .03, [&](double x) { return .12 * noise(rng) * std::exp(-x * 120); });
        double note = 110 * std::pow(2.0, (k / 4 % 4) * 3 / 12.0);
        if (k % 4 == 0) hit(t, beat * 4, [&](double x) { return .1 * (std::sin(2 * pi * note * x) + std::sin(2 * pi * note * 1.5 * x)); });
        if (rng() % 3 == 0) hit(t + beat * (rng() % 4) / 4, .2, [&](double x) { return .12 * std::sin(2 * pi * note * 4 * x) * std::exp(-x * 8); });
    }
    for (auto& s : out) s += noise(rng) * .01f;
    return out;
}

double offBeat(double a, double b, double beat) {
    double d = std::fmod(std::abs(a - b), beat);
    return std::min(d, beat - d);
}

int main(int argc, char** argv) {
    if (argc > 1) {
        std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
        std::vector<float> song(static_cast<size_t>(file.tellg()) / 4);
        file.seekg(0);
        file.read(reinterpret_cast<char*>(song.data()), song.size() * 4);
        auto start = std::chrono::steady_clock::now();
        auto onsets = listen(song, 44100);
        auto middle = std::chrono::steady_clock::now();
        auto r = detect(onsets);
        auto end = std::chrono::steady_clock::now();
        printf("%.2f %.3f %s %.0f+%.0fms", r.bpm, r.firstBeat, r.sure ? "sure" : "unsure",
            std::chrono::duration<double, std::milli>(middle - start).count(), std::chrono::duration<double, std::milli>(end - middle).count());
        return 0;
    }
    int passed = 0, failed = 0;
    auto check = [&](bool ok, std::string const& what) { ok ? passed++ : failed++; if (!ok) printf("FAILED %s\n", what.c_str()); };

    unsigned seed = 1;
    double worst = 0.0;
    for (double bpm : {85.0, 100.0, 110.0, 120.0, 126.0, 128.0, 128.5, 133.33, 140.0, 150.0, 160.0, 170.0, 174.0, 180.0, 190.0}) {
        for (int style = 0; style < 3; style++) {
            double rate = style == 1 ? 48000 : 44100, first = .05 + (seed * 37 % 100) / 100.0 * 60 / bpm;
            auto onsets = listen(make(bpm, first, 100, rate, style, seed), rate, 1000 + seed * 333);
            auto r = detect(onsets);
            seed++;
            double ratio = r.bpm / bpm, octave = ratio > 1.5 ? 2 : ratio < .75 ? .5 : 1;
            auto name = std::to_string(bpm) + " style " + std::to_string(style) + " -> " + std::to_string(r.bpm) + " first " + std::to_string(first) + " -> " + std::to_string(r.firstBeat);
            // Half or double is allowed for drums that really play at half speed
            check(std::abs(r.bpm / octave - bpm) < .03 && (octave == 1 || style == 1 || bpm < 90 || bpm > 185), name);
            auto known = findFirstBeat(onsets, bpm);
            double off = offBeat(known, first, 60 / bpm);
            worst = std::max(worst, off);
            check(off < .012, name + " beat off by " + std::to_string(off));

            // Shaky tapping still has to give the exact tempo
            std::mt19937 rng(seed);
            std::normal_distribution<double> shake(0, .025);
            std::vector<double> taps;
            for (int i = 0; i < 12; i++) taps.push_back(5 + i * 60 / bpm + shake(rng));
            float tapped = fromTaps(taps, &onsets);
            check(std::abs(tapped - bpm) < .03, name + " tapped " + std::to_string(tapped));
        }
    }
    printf("beats are at most %.1f ms off\n", worst * 1000);

    check(detect({}).bpm == 0.f, "no song");
    check(detect(listen(std::vector<float>(44100 * 20), 44100)).bpm == 0.f, "silence");
    check(detect(listen(std::vector<float>(44100 * 2, .5f), 44100)).bpm == 0.f, "too short");
    check(fromTaps({1, 2, 3}, nullptr) == 0.f, "too few taps");
    check(fromTaps({1, 1, 1, 1}, nullptr) == 0.f, "taps at once");
    check(fromTaps({1, 1.5, 2, 2.5, 3}, nullptr) == 120.f, "taps without a song");
    // The ruler
    using sylen::Beat, sylen::Tempo, sylen::beatsUntil;
    auto normal = [](float time) { return time * 300.f; };
    auto beats = beatsUntil({120.f, 0.f, 4}, 0.0, 1500.f, normal);
    check(beats[0].x == 0.f && beats[0].bar == 1 && beats[0].start, "ruler starts at the first beat");
    check(beats[4].x == 600.f && beats[4].bar == 2 && beats[4].start && !beats[3].start, "ruler second bar");
    check(beats.back().x > 1500.f && beats.size() < 13, "ruler end");
    beats = beatsUntil({120.f, 1.25f, 4}, 0.0, 1500.f, normal);
    check(std::abs(beats[0].x - 75.f) < .01f && beats[0].bar == 0 && !beats[0].start, "beats before the first one");
    check(std::abs(beats[2].x - 375.f) < .01f && beats[2].bar == 1 && beats[2].start, "first beat later in the song");
    beats = beatsUntil({120.f, .25f, 4}, 10.0, 1500.f, normal);
    check(std::abs(beats[0].x - 75.f) < .01f && beats[0].bar == 6 && beats[0].start, "song starts partway");
    beats = beatsUntil({150.f, .0f, 3}, 0.0, 1500.f, [](float t) { return t < 1.f ? t * 300.f : 300.f + (t - 1.f) * 600.f; });
    check(beats[3].bar == 2 && std::abs(beats[3].x - 420.f) < .01f, "speed portal and 3 beats a bar");
    check(beatsUntil({0.f, 0.f, 4}, 0.0, 1500.f, normal).empty() && beatsUntil({120.f, 0.f, 0}, 0.0, 1500.f, normal).empty(), "no tempo, no ruler");
    check(beatsUntil({999.f, 0.f, 4}, 0.0, 1e9f, normal).size() == 6000, "ruler has a limit");
    check(beatsUntil({120.f, 0.f, 4}, 0.0, 1e9f, [](float) { return NAN; }).empty(), "broken positions");
    check(sylen::barsPerLabel(30.f, 26.f) == 1 && sylen::barsPerLabel(10.f, 26.f) == 4 && sylen::barsPerLabel(0.f, 26.f) == 1024, "label spacing");
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
