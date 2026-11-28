// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Linear-phase FIR half-band 2x up/down-samplers (Kaiser window), cascaded to 2x / 4x / 8x / 16x.
// Taken from Clipper 73, extended with a fourth stage. The latency is the same at every factor.
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>

namespace ec {

namespace hbdesign {

inline double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 80; ++k)
    {
        const double q = x / (2.0 * k);
        term *= q * q;
        sum += term;
        if (term < 1e-18 * sum) break;
    }
    return sum;
}

// Half-band low-pass h[n], n = -M..M (M odd): h[0] = 0.5, h[even != 0] = 0.
// Returns t[i] = h[2i+1], i = 0..(M-1)/2, normalised so the DC gain is exactly 1.
inline std::vector<double> oddTaps (int M, double beta)
{
    const double pi = 3.14159265358979323846;
    std::vector<double> t;
    const double i0b = besselI0 (beta);
    for (int k = 1; k <= M; k += 2)
    {
        const double r = (double) k / (double) (M + 1);
        const double w = besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
        t.push_back (std::sin (pi * k / 2.0) / (pi * k) * w);
    }
    double s = 0.0;
    for (double v : t) s += v;
    for (double& v : t) v *= 0.25 / s;      // 0.5 + 2 * sum(t) = 1
    return t;
}

} // namespace hbdesign

// One 2x stage.
//  up():   1 low-rate sample  -> 2 high-rate samples (even = original sample, odd = half-sample)
//  down(): 2 high-rate samples (even, odd) -> 1 low-rate sample
// Latency of up() followed by down(): M low-rate samples.
class HalfbandStage
{
public:
    void setup (int M_, double beta)
    {
        M = M_;
        t = hbdesign::oddTaps (M, beta);
        L = (int) t.size();                         // (M + 1) / 2
        upBuf.assign ((size_t) (4 * L), 0.0);
        dnBuf.assign ((size_t) (4 * L), 0.0);
        evBuf.assign ((size_t) std::max (1, L), 0.0);
        reset();
    }

    void reset()
    {
        std::fill (upBuf.begin(), upBuf.end(), 0.0);
        std::fill (dnBuf.begin(), dnBuf.end(), 0.0);
        std::fill (evBuf.begin(), evBuf.end(), 0.0);
        upPos = dnPos = evPos = 0;
    }

    int getM() const { return M; }

    inline void up (double x, double& yEven, double& yOdd) noexcept
    {
        const double* h = push (upBuf, upPos, x);     // h[j] = x[N - j]
        double acc = 0.0;
        for (int i = 0; i < L; ++i)
            acc += t[(size_t) i] * (h[L + i] + h[L - 1 - i]);
        yEven = h[L];                                  // x[N - L]
        yOdd  = 2.0 * acc;                             // between x[N - L] and x[N - L + 1]
    }

    inline double down (double xEven, double xOdd) noexcept
    {
        const double* g = push (dnBuf, dnPos, xOdd);   // g[j] = o[P - j]
        double acc = 0.0;
        for (int i = 0; i < L; ++i)
            acc += t[(size_t) i] * (g[L + i] + g[L - 1 - i]);
        // even sample delayed by L - 1 pairs
        double ev;
        if (L - 1 == 0) ev = xEven;
        else
        {
            ev = evBuf[(size_t) evPos];
            evBuf[(size_t) evPos] = xEven;
            evPos = (evPos + 1) % (L - 1);
        }
        return 0.5 * ev + acc;
    }

private:
    // Ring buffer of length 2L stored twice, so the newest 2L values are contiguous from the returned pointer.
    inline const double* push (std::vector<double>& b, int& pos, double v) noexcept
    {
        const int n = 2 * L;
        pos = (pos == 0 ? n : pos) - 1;
        b[(size_t) pos] = v;
        b[(size_t) (pos + n)] = v;
        return &b[(size_t) pos];
    }

    int M = 1, L = 1;
    std::vector<double> t, upBuf, dnBuf, evBuf;
    int upPos = 0, dnPos = 0, evPos = 0;
};

// Oversampling by 1 (off), 2, 4, 8 or 16 (cascaded half-band stages) with a constant total latency:
// shorter chains are padded with a delay at the oversampled rate.
class Oversampler
{
public:
    static constexpr int maxStages = 4, maxFactor = 16;
    static constexpr int Ms[maxStages] = { 69, 13, 9, 7 };    // stage half-lengths (odd)
    static constexpr int latencyHost = 79;                   // ceil(69 + 13/2 + 9/4 + 7/8)

    void prepare (int factor_)
    {
        stages = 0;
        while ((1 << stages) < factor_ && stages < maxStages) ++stages;
        factor = 1 << stages;
        if (! designed)                                       // filters are designed once (allocates)
        {
            const double beta = 0.1102 * (100.0 - 8.7);       // ~100 dB stop band
            for (int s = 0; s < maxStages; ++s) st[s].setup (Ms[s], beta);
            padBuf.reserve ((size_t) latencyHost + 1);
            designed = true;
        }
        // latency of the chain in samples at the oversampled rate
        int chain = 0;
        for (int s = 0; s < stages; ++s) chain += Ms[s] * (factor >> s);
        pad = latencyHost * factor - chain;
        padBuf.assign ((size_t) std::max (1, pad), 0.0);      // within the reserved capacity: no allocation
        reset();
    }

    void reset()
    {
        for (auto& s : st) s.reset();
        std::fill (padBuf.begin(), padBuf.end(), 0.0);
        padPos = 0;
    }

    int getFactor() const { return factor; }

    // prepare() may be called again from the audio thread to change the factor: after the first call
    // it does not allocate.

    // one host sample -> out[factor]
    inline void upsample (double x, double* out) noexcept
    {
        out[0] = x;
        int n = 1;
        for (int s = 0; s < stages; ++s)
        {
            for (int i = 0; i < n; ++i)             // in time order (the stage keeps state)
            {
                double e, o;
                st[s].up (out[i], e, o);
                tmp[2 * i] = e; tmp[2 * i + 1] = o;
            }
            n *= 2;
            for (int i = 0; i < n; ++i) out[i] = tmp[i];
        }
        if (pad > 0)
            for (int i = 0; i < factor; ++i) out[i] = delay (out[i]);
    }

    // in[factor] -> one host sample
    inline double downsample (const double* in) noexcept
    {
        int n = factor;
        for (int i = 0; i < n; ++i) tmp[i] = in[i];
        for (int s = stages - 1; s >= 0; --s)
        {
            n /= 2;
            for (int i = 0; i < n; ++i) tmp[i] = st[s].down (tmp[2 * i], tmp[2 * i + 1]);
        }
        return tmp[0];
    }

private:
    inline double delay (double v) noexcept
    {
        const double o = padBuf[(size_t) padPos];
        padBuf[(size_t) padPos] = v;
        padPos = (padPos + 1) % pad;
        return o;
    }

    bool designed = false;
    int factor = 1, stages = 0, pad = 0, padPos = 0;
    HalfbandStage st[maxStages];
    std::vector<double> padBuf;
    double tmp[maxFactor] {};
};

} // namespace ec
