// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Loudness meter after ITU-R BS.1770-4 / EBU R128 (no JUCE):
//   - K-weighting per channel with the standard's own filter design (exact at any sample rate; the
//     generic shelf in Filters.h, used by Match for a ratio only, reads about 0.25 LU low), channel weights 1.
//   - Momentary: mean square over the last 400 ms, updated every 100 ms.
//   - Integrated: 400 ms blocks overlapping by 75 % (one per 100 ms), absolute gate -70 LUFS, then a
//     relative gate 10 LU under the mean of the blocks above the absolute gate. Gated blocks are kept in a
//     0.1 LU histogram, so the measurement can run for hours without growing.
// process() runs on the audio thread (no allocation, no lock); the results are atomics for the editor.
// reset() can be called from any thread: it is applied at the start of the next process().
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace ec {

// BS.1770 pre-filter (shelf) and RLB high-pass, designed as in the standard's reference implementation.
class KWeightingBS1770
{
public:
    void set (double fs)
    {
        const double pi = 3.14159265358979323846;
        {   // high shelf
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (pi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            s.b0 = (Vh + Vb * K / Q + K * K) / a0; s.b1 = 2.0 * (K * K - Vh) / a0; s.b2 = (Vh - Vb * K / Q + K * K) / a0;
            s.a1 = 2.0 * (K * K - 1.0) / a0;       s.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {   // high-pass
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (pi * f0 / fs), a0 = 1.0 + K / Q + K * K;
            h.b0 = 1.0; h.b1 = -2.0; h.b2 = 1.0;
            h.a1 = 2.0 * (K * K - 1.0) / a0; h.a2 = (1.0 - K / Q + K * K) / a0;
        }
        reset();
    }
    void reset() { s.z1 = s.z2 = h.z1 = h.z2 = 0.0; }
    inline double process (double x) noexcept { return h.process (s.process (x)); }
private:
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        inline double process (double x) noexcept        // transposed direct form II
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    } s, h;
};

class LoudnessMeter
{
public:
    static constexpr float noValue = -1000.0f;            // "no measurement yet"

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        for (auto& k : kw) k.set (fs);
        subLen = std::max (1, (int) std::lround (0.1 * fs));
        clear();
    }

    void reset() { resetRequest = true; }

    // ch: numCh channel pointers (1 or 2), n samples.
    void process (const float* const* ch, int numCh, int n) noexcept
    {
        beginBlock();
        numCh = std::min (numCh, 2);
        for (int i = 0; i < n; ++i)
        {
            double v[2] = { ch[0][i], numCh > 1 ? ch[1][i] : 0.0 };
            push (v, numCh);
        }
    }

    // Sample by sample (inside a processing loop): beginBlock() once per block, then push() per sample.
    void beginBlock() noexcept { if (resetRequest.exchange (false)) clear(); }
    inline void push (const double* v, int numCh) noexcept
    {
        for (int c = 0; c < std::min (numCh, 2); ++c)
        {
            const double y = kw[c].process (v[c]);
            subSum += y * y;
        }
        if (++subPos >= subLen) endSubBlock();
    }

    float getMomentary() const { return momentary.load(); }
    float getShortTerm() const { return shortTerm.load(); }          // 3 s window, noValue for the first 3 s
    float getIntegrated() const { return integrated.load(); }

    static double toLufs (double meanSquare) { return -0.691 + 10.0 * std::log10 (std::max (meanSquare, 1e-20)); }

private:
    static constexpr double absGate = -70.0, relGate = -10.0, binWidth = 0.1, histTop = 10.0;
    static constexpr int numBins = (int) ((histTop - absGate) / binWidth);     // -70 .. +10 LUFS

    void clear()
    {
        for (auto& k : kw) k.reset();
        subSum = 0.0; subPos = 0; filled = 0; ring.fill (0.0); ringPos = 0;
        hCount.fill (0); hSum.fill (0.0);
        momentary = noValue; shortTerm = noValue; integrated = noValue;
    }

    void endSubBlock()
    {
        // 100 ms sub-blocks; momentary = mean of the last 4 (400 ms), short-term = of the last 30 (3 s),
        // both ungated and updated every 100 ms (EBU R128 / Tech 3341)
        ring[(size_t) ringPos] = subSum / subLen;                 // mean square of this 100 ms
        ringPos = (ringPos + 1) % ringLen;
        subSum = 0.0; subPos = 0;
        if (filled < ringLen) ++filled;
        if (filled >= ringLen)
        {
            double s3 = 0.0;
            for (double r : ring) s3 += r;
            shortTerm = (float) toLufs (s3 / ringLen);
        }
        if (filled < 4) return;                                   // the first 400 ms block

        double block = 0.0;                                       // last 400 ms
        for (int k = 1; k <= 4; ++k) block += ring[(size_t) ((ringPos - k + ringLen) % ringLen)];
        block *= 0.25;
        const double l = toLufs (block);
        momentary = (float) l;
        if (l > absGate)
        {
            const int b = std::clamp ((int) ((l - absGate) / binWidth), 0, numBins - 1);
            ++hCount[(size_t) b];
            hSum[(size_t) b] += block;
        }
        updateIntegrated();
    }

    void updateIntegrated()
    {
        long long n = 0; double s = 0.0;
        for (int b = 0; b < numBins; ++b) { n += hCount[(size_t) b]; s += hSum[(size_t) b]; }
        if (n == 0) { integrated = noValue; return; }
        const double gate = toLufs (s / (double) n) + relGate;
        const int first = std::clamp ((int) std::ceil ((gate - absGate) / binWidth), 0, numBins);
        long long n2 = 0; double s2 = 0.0;
        for (int b = first; b < numBins; ++b) { n2 += hCount[(size_t) b]; s2 += hSum[(size_t) b]; }
        integrated = n2 > 0 ? (float) toLufs (s2 / (double) n2) : noValue;
    }

    double fs = 44100.0;
    KWeightingBS1770 kw[2];
    int subLen = 4410, subPos = 0, filled = 0, ringPos = 0;
    double subSum = 0.0;
    static constexpr int ringLen = 30;                        // 3 s of 100 ms sub-blocks
    std::array<double, ringLen> ring {};
    std::array<long long, numBins> hCount {};
    std::array<double, numBins> hSum {};
    std::atomic<bool> resetRequest { false };
    std::atomic<float> momentary { noValue }, shortTerm { noValue }, integrated { noValue };
};

} // namespace ec
