#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>
#include <utility>
#include <vector>

// Works out a song's tempo. Nothing in here touches the game, so tests/ can run it on its own.
namespace sylen::tempo {
    inline constexpr float PER_SECOND = 100.f; // how often the song is looked at

    // How much new sound starts at every moment of the song
    struct Onsets {
        std::vector<float> all;
        std::vector<float> low;   // only kicks and bass
        std::vector<float> level; // plain loudness, for drawing
        double start = 0.0;       // the time of the first value

        double seconds() const { return all.size() / PER_SECOND; }
    };

    struct Result {
        float bpm = 0.f; // 0 if nothing was found
        float firstBeat = 0.f;
        bool sure = false;
    };

    // Takes the song in pieces of any size, so it never has to be in memory as a whole
    class Listener {
        static constexpr int SIZE = 1024, BANDS = 24;

        double m_rate;
        std::vector<float> m_buffer;
        size_t m_begin = 0;       // how many samples were thrown away
        size_t m_frame = 0;
        std::array<float, SIZE> m_window;
        std::array<int, BANDS + 1> m_edges;
        std::array<float, BANDS> m_before {};
        Onsets m_out;

        static void transform(std::array<std::complex<float>, SIZE>& data) {
            static auto const turns = [] {
                std::array<std::complex<float>, SIZE / 2> t;
                for (int i = 0; i < SIZE / 2; i++) t[i] = std::polar(1.f, -2.f * std::numbers::pi_v<float> * i / SIZE);
                return t;
            }();
            for (int i = 1, j = 0; i < SIZE; i++) {
                int bit = SIZE >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap(data[i], data[j]);
            }
            for (int size = 2; size <= SIZE; size *= 2) {
                for (int from = 0; from < SIZE; from += size) {
                    for (int i = 0; i < size / 2; i++) {
                        auto a = data[from + i], b = data[from + i + size / 2] * turns[i * (SIZE / size)];
                        data[from + i] = a + b;
                        data[from + i + size / 2] = a - b;
                    }
                }
            }
        }

        void look(float const* samples) {
            std::array<std::complex<float>, SIZE> data;
            float loud = 0.f;
            for (int i = 0; i < SIZE; i++) {
                data[i] = samples[i] * m_window[i];
                loud += samples[i] * samples[i];
            }
            transform(data);
            float all = 0.f, low = 0.f;
            for (int band = 0; band < BANDS; band++) {
                float power = 0.f;
                for (int i = m_edges[band]; i < m_edges[band + 1]; i++) power += std::abs(data[i]);
                float now = std::log1p(power / (m_edges[band + 1] - m_edges[band]) * 10.f);
                float rise = std::max(0.f, now - m_before[band]);
                m_before[band] = now;
                all += rise;
                if (m_edges[band + 1] * m_rate / SIZE < 200.0) low += rise;
            }
            // The very first moment isn't a beat, the song just starts there
            if (m_out.all.empty()) all = low = 0.f;
            m_out.all.push_back(all);
            m_out.low.push_back(low);
            m_out.level.push_back(std::sqrt(loud / SIZE));
        }

    public:
        explicit Listener(double rate) : m_rate(rate) {
            for (int i = 0; i < SIZE; i++) m_window[i] = .5f - .5f * std::cos(2.f * std::numbers::pi_v<float> * i / SIZE);
            // Narrow bands for the bass, wide ones for the high sounds
            double lowest = 40.0, highest = std::min(16000.0, rate * .48);
            int last = 0;
            for (int band = 0; band <= BANDS; band++) {
                int bin = static_cast<int>(lowest * std::pow(highest / lowest, double(band) / BANDS) * SIZE / rate);
                last = m_edges[band] = std::max(bin, last + 1);
            }
            // A new sound shows up strongest while it's entering the window, a bit after its middle
            m_out.start = SIZE * .64 / rate;
        }

        // One value per moment, left and right already mixed together
        void hear(float const* samples, size_t count) {
            m_buffer.insert(m_buffer.end(), samples, samples + count);
            while (true) {
                auto from = static_cast<size_t>(std::llround(m_frame * m_rate / PER_SECOND));
                if (from + SIZE > m_begin + m_buffer.size()) break;
                look(&m_buffer[from - m_begin]);
                m_frame++;
            }
            auto next = static_cast<size_t>(std::llround(m_frame * m_rate / PER_SECOND));
            size_t drop = std::min(next - m_begin, m_buffer.size());
            if (drop > 1 << 16) {
                m_buffer.erase(m_buffer.begin(), m_buffer.begin() + drop);
                m_begin += drop;
            }
        }

        Onsets finish() { return std::move(m_out); }
    };

    // Takes away the average around each moment, so quiet parts count as much as loud ones
    inline std::vector<float> evened(std::vector<float> const& in) {
        int n = static_cast<int>(in.size()), reach = static_cast<int>(PER_SECOND * .4f), wide = static_cast<int>(PER_SECOND * 4.f);
        std::vector<double> sum(n + 1, 0.0), square(n + 1, 0.0);
        for (int i = 0; i < n; i++) sum[i + 1] = sum[i] + in[i], square[i + 1] = square[i] + double(in[i]) * in[i];
        std::vector<float> out(n);
        double overall = n ? std::sqrt(square[n] / n) : 0.0;
        for (int i = 0; i < n; i++) {
            int a = std::max(0, i - reach), b = std::min(n, i + reach + 1);
            double mean = (sum[b] - sum[a]) / (b - a);
            a = std::max(0, i - wide), b = std::min(n, i + wide + 1);
            double strength = std::sqrt((square[b] - square[a]) / (b - a)) + overall * .25 + 1e-9;
            out[i] = static_cast<float>(std::max(0.0, in[i] - mean) / strength);
        }
        return out;
    }

    // How well the song repeats at this many times per second, and where in the cycle it peaks
    inline std::complex<double> follow(std::vector<float> const& x, int from, int to, double perSecond) {
        auto step = std::polar(1.0, -2.0 * std::numbers::pi * perSecond / PER_SECOND);
        auto turn = std::polar(1.0, -2.0 * std::numbers::pi * perSecond / PER_SECOND * from);
        std::complex<double> total = 0.0;
        for (int i = from; i < to; i++) {
            total += double(x[i]) * turn;
            turn *= step;
        }
        return total;
    }

    // Where the beats are, for a tempo that's already known
    inline float findFirstBeat(Onsets const& onsets, float bpm, int beatsPerBar = 4) {
        if (onsets.all.empty() || bpm <= 0.f) return 0.f;
        auto all = evened(onsets.all), low = evened(onsets.low);
        int n = static_cast<int>(all.size());
        double period = 60.0 / bpm;
        auto at = [&](std::vector<float> const& x, double time) {
            double place = (time - onsets.start) * PER_SECOND;
            int i = static_cast<int>(std::floor(place));
            if (i < 0 || i + 1 >= n) return 0.0;
            double part = place - i;
            return x[i] * (1.0 - part) + x[i + 1] * part;
        };
        double best = -1.0, phase = 0.0;
        int tries = static_cast<int>(std::ceil(period * 500.0));
        for (int t = 0; t < tries; t++) {
            double offset = period * t / tries, score = 0.0;
            for (double time = offset; time < onsets.seconds(); time += period) {
                for (double aside : {-.01, 0.0, .01}) score += (at(all, time + aside) + 2.0 * at(low, time + aside)) * (aside == 0.0 ? 1.0 : .6);
            }
            if (score > best) best = score, phase = offset;
        }
        // The first beat of a bar usually has the strongest bass
        int strongest = 0;
        best = -1.0;
        for (int beat = 0; beat < beatsPerBar; beat++) {
            double score = 0.0;
            for (double time = phase + beat * period; time < onsets.seconds(); time += period * beatsPerBar) {
                score += at(low, time) + .5 * at(all, time);
            }
            if (score > best * 1.03) best = score, strongest = beat;
        }
        return static_cast<float>(phase + strongest * period);
    }

    // The exact tempo close to a rough one
    inline double sharpen(std::vector<float> const& x, double bpm, double reach) {
        int n = static_cast<int>(x.size());
        auto score = [&](double at) {
            double total = 0.0;
            for (int multiple : {1, 2, 4}) total += std::abs(follow(x, 0, n, at / 60.0 * multiple));
            return total;
        };
        double step = 60.0 / (n / PER_SECOND) / 16.0;
        double best = bpm, high = -1.0;
        for (double at = bpm - reach; at <= bpm + reach; at += step) {
            if (double s = score(at); s > high) high = s, best = at;
        }
        for (; step > .0005; step /= 2.0) {
            for (double at : {best - step / 2.0, best + step / 2.0}) {
                if (double s = score(at); s > high) high = s, best = at;
            }
        }
        return best;
    }

    inline float tidy(double bpm, double seconds) {
        // Nearly every song has a whole tempo. Use it if that stays on the beat until the end.
        for (double part : {1.0, 2.0}) {
            double neat = std::round(bpm * part) / part;
            if (std::abs(neat - bpm) / 60.0 * seconds < (part == 1.0 ? .2 : .08)) return static_cast<float>(neat);
        }
        return static_cast<float>(std::round(bpm * 100.0) / 100.0);
    }

    inline Result detect(Onsets const& onsets, int beatsPerBar = 4) {
        Result result;
        auto all = evened(onsets.all), low = evened(onsets.low);
        int n = static_cast<int>(all.size());
        if (onsets.seconds() < 6.0) return result;
        std::vector<float> both(n);
        for (int i = 0; i < n; i++) both[i] = all[i] + .5f * low[i];
        if (std::accumulate(both.begin(), both.end(), 0.0) <= 0.0) return result;

        // Look at short pieces on their own, so breaks and drops don't confuse it
        constexpr double SLOWEST = 60.0, FASTEST = 220.0, STEP = .5;
        int piece = std::min(n, static_cast<int>(PER_SECOND * 12.f)), hop = std::max(1, piece / 2);
        int count = static_cast<int>(FASTEST * 4 / STEP) + 1, first = static_cast<int>(SLOWEST / 4.0 / STEP);
        std::vector<double> strength(count, 0.0);
        std::vector<float> part(piece);
        for (int from = 0; from + piece <= n; from += hop) {
            double energy = 0.0;
            for (int i = 0; i < piece; i++) {
                part[i] = both[from + i] * (.5f - .5f * std::cos(2.f * std::numbers::pi_v<float> * i / piece));
                energy += part[i];
            }
            if (energy <= 1e-6) continue;
            for (int i = first; i < count; i++) strength[i] += std::abs(follow(part, 0, piece, i * STEP / 60.0)) / energy;
        }
        auto around = [&](double bpm) {
            int middle = static_cast<int>(std::lround(bpm / STEP));
            double most = 0.0;
            for (int i = std::max(first, middle - 1); i <= std::min(count - 1, middle + 1); i++) most = std::max(most, strength[i]);
            return most;
        };
        double best = 0.0, second = 0.0, found = 0.0;
        std::vector<std::pair<double, double>> scores;
        for (double bpm = SLOWEST; bpm <= FASTEST; bpm += STEP) {
            double score = around(bpm) + .5 * around(bpm * 2.0) + .25 * around(bpm * 4.0) + .4 * around(bpm / 2.0) + .2 * around(bpm / 4.0);
            // Most songs people build levels to are somewhere around 130
            double away = std::log2(bpm / 130.0) / .55;
            score *= std::exp(-.5 * away * away);
            scores.push_back({bpm, score});
            if (score > best) best = score, found = bpm;
        }
        for (auto [bpm, score] : scores) {
            if (std::abs(bpm - found) > 4.0) second = std::max(second, score);
        }
        if (best <= 0.0) return result;

        result.bpm = tidy(sharpen(both, found, 1.0), onsets.seconds());
        result.firstBeat = findFirstBeat(onsets, result.bpm, beatsPerBar);
        result.sure = best > second * 1.15;
        return result;
    }

    // Tapping along is never exact, so use it as a hint and let the song decide
    inline float fromTaps(std::vector<double> const& taps, Onsets const* onsets) {
        if (taps.size() < 4) return 0.f;
        // The line that fits all taps best
        double n = static_cast<double>(taps.size()), middle = (n - 1.0) / 2.0;
        double mean = std::accumulate(taps.begin(), taps.end(), 0.0) / n, top = 0.0, bottom = 0.0;
        for (size_t i = 0; i < taps.size(); i++) {
            top += (i - middle) * (taps[i] - mean);
            bottom += (i - middle) * (i - middle);
        }
        if (top <= 0.0) return 0.f;
        double bpm = 60.0 / (top / bottom);
        if (bpm < 20.0 || bpm > 400.0) return 0.f;
        if (!onsets || onsets->seconds() < 6.0) return static_cast<float>(std::round(bpm));
        return tidy(sharpen(evened(onsets->all), bpm, bpm * .04), onsets->seconds());
    }
}
