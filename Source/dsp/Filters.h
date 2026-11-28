// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Small building blocks: one-pole and biquad filters, first-order shelf, DC blocker,
// a true-peak (8x) estimator and a lookahead gain computer.
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>

namespace ec {

constexpr double kPi = 3.14159265358979323846;

struct OnePoleLP
{
    double a = 1.0, z = 0.0;
    void set (double fc, double fs) { a = 1.0 - std::exp (-2.0 * kPi * fc / fs); }
    void reset() { z = 0.0; }
    inline double process (double x) noexcept { z += a * (x - z); return z; }
};

// Coefficient of a one-pole smoother/envelope with time constant t (seconds).
inline double timeCoef (double t, double fs) { return t <= 0.0 ? 1.0 : 1.0 - std::exp (-1.0 / (t * fs)); }

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0.0; }
    inline double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void lowpass (double fc, double q, double fs)
    {
        const double w = 2.0 * kPi * std::min (fc, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double n = 1.0 / (1.0 + al);
        b0 = (1.0 - c) * 0.5 * n; b1 = (1.0 - c) * n; b2 = b0; a1 = -2.0 * c * n; a2 = (1.0 - al) * n;
    }
    void highpass (double fc, double q, double fs)
    {
        const double w = 2.0 * kPi * std::min (fc, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double n = 1.0 / (1.0 + al);
        b0 = (1.0 + c) * 0.5 * n; b1 = -(1.0 + c) * n; b2 = b0; a1 = -2.0 * c * n; a2 = (1.0 - al) * n;
    }
    void highshelf (double fc, double gainDb, double q, double fs)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2.0 * kPi * std::min (fc, 0.45 * fs) / fs;
        const double c = std::cos (w), al = std::sin (w) / (2.0 * q), sq = 2.0 * std::sqrt (A) * al;
        const double n = 1.0 / ((A + 1.0) - (A - 1.0) * c + sq);
        b0 = A * ((A + 1.0) + (A - 1.0) * c + sq) * n;
        b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * c) * n;
        b2 = A * ((A + 1.0) + (A - 1.0) * c - sq) * n;
        a1 = 2.0 * ((A - 1.0) - (A + 1.0) * c) * n;
        a2 = ((A + 1.0) - (A - 1.0) * c - sq) * n;
    }
    void bandpass (double fc, double q, double fs)      // 0 dB peak gain
    {
        const double w = 2.0 * kPi * std::min (fc, 0.45 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2.0 * q);
        const double n = 1.0 / (1.0 + al);
        b0 = al * n; b1 = 0.0; b2 = -al * n; a1 = -2.0 * c * n; a2 = (1.0 - al) * n;
    }
};

// First-order shelf: gain 1 at DC, gain G at high frequencies, pole at fc (bilinear, prewarped).
// inverse = true gives the exact inverse filter (stable for G > 0).
struct Shelf1
{
    double b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;
    void reset() { x1 = y1 = 0.0; }
    void set (double fc, double G, double fs, bool inverse)
    {
        const double K = std::tan (kPi * std::min (fc, 0.45 * fs) / fs);
        if (! inverse) { const double n = 1.0 / (1.0 + K); b0 = (G + K) * n; b1 = (K - G) * n; a1 = (K - 1.0) * n; }
        else           { const double n = 1.0 / (G + K);   b0 = (1.0 + K) * n; b1 = (K - 1.0) * n; a1 = (K - G) * n; }
    }
    inline double process (double x) noexcept
    {
        const double y = b0 * x + b1 * x1 - a1 * y1;
        x1 = x; y1 = y;
        return y;
    }
};

struct DcBlocker
{
    double R = 0.9995, x1 = 0, y1 = 0;
    void set (double fs) { R = 1.0 - 2.0 * kPi * 5.0 / fs; }
    void reset() { x1 = y1 = 0.0; }
    inline double process (double x) noexcept { const double y = x - x1 + R * y1; x1 = x; y1 = y; return y; }
};

// True-peak estimator: max of |x| and seven interpolated points between samples (8x, windowed sinc).
// estimate() returns the true peak around the sample pushed `delay` calls earlier.
class TruePeakMeter
{
public:
    static constexpr int taps = 32, delay = 16, phases = 8;
    TruePeakMeter()
    {
        for (int p = 1; p < phases; ++p)
        {
            double s = 0.0;
            for (int j = 0; j < taps; ++j)
            {
                const double t = (double) j - delay + p / (double) phases;          // distance to sample x[n - j]
                const double r = t / (delay + 0.5);
                const double w = std::abs (r) < 1.0 ? bessel0 (6.0 * std::sqrt (1.0 - r * r)) / bessel0 (6.0) : 0.0;
                h[p - 1][j] = (std::abs (t) < 1e-12 ? 1.0 : std::sin (kPi * t) / (kPi * t)) * w;
                s += h[p - 1][j];
            }
            for (int j = 0; j < taps; ++j) h[p - 1][j] /= s;
        }
    }
    void reset() { std::fill (std::begin (buf), std::end (buf), 0.0); pos = 0; }
    inline double estimate (double x) noexcept
    {
        pos = (pos + taps - 1) % taps;
        buf[pos] = x; buf[pos + taps] = x;                  // buf[pos + j] = x[n - j]
        const double* b = &buf[pos];
        double m = std::abs (b[delay]);
        for (int p = 0; p < phases - 1; ++p)
        {
            double acc = 0.0;
            for (int j = 0; j < taps; ++j) acc += h[p][j] * b[j];
            m = std::max (m, std::abs (acc));
        }
        return m;
    }
private:
    static double bessel0 (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 60; ++k) { const double q = x / (2.0 * k); term *= q * q; sum += term; if (term < 1e-16 * sum) break; }
        return sum;
    }
    double h[phases - 1][taps] {};
    double buf[2 * taps] {};
    int pos = 0;
};

// K-weighting (ITU-R BS.1770 pre-filter: high shelf +4 dB, high-pass 38 Hz) for loudness measurement.
struct KWeighting
{
    Biquad shelf, hp;
    void set (double fs) { shelf.highshelf (1681.97, 3.99984, 0.7072, fs); hp.highpass (38.135, 0.5003, fs); }
    void reset() { shelf.reset(); hp.reset(); }
    inline double process (double x) noexcept { return hp.process (shelf.process (x)); }
};

// Minimum over the last W pushed values (monotonic deque, O(1) amortised). Allocates in prepare() only.
class SlidingMin
{
public:
    void prepare (int window)
    {
        W = std::max (1, window);
        val.assign ((size_t) W + 1, 1.0);
        idx.assign ((size_t) W + 1, 0);
        reset();
    }
    void reset() { head = 0; count = 0; n = 0; }
    inline double push (double v) noexcept
    {
        const int cap = W + 1;
        while (count > 0 && val[(size_t) ((head + count - 1) % cap)] >= v) --count;
        const int pos = (head + count) % cap;
        val[(size_t) pos] = v; idx[(size_t) pos] = n; ++count;
        while (idx[(size_t) head] <= n - W) { head = (head + 1) % cap; --count; }
        ++n;
        return val[(size_t) head];
    }
private:
    std::vector<double> val;
    std::vector<long long> idx;
    int W = 1, head = 0, count = 0;
    long long n = 0;
};

// Lookahead gain: required gain r per sample in, smooth gain out, to apply to the audio delayed by
// `lookahead` samples. Hold window >= lookahead + 1 guarantees gain <= r of the sample it is applied to;
// a longer window adds a hold. Attack = moving average over the lookahead (gradual), release one-pole.
class LookaheadGain
{
public:
    void prepare (int lookahead, int holdWindow)
    {
        L = std::max (1, lookahead);
        hold.prepare (std::max (L + 1, holdWindow));
        ma.assign ((size_t) L, 1.0);
        reset();
    }
    void setRelease (double coef) { rel = coef; }
    void reset()
    {
        hold.reset();
        std::fill (ma.begin(), ma.end(), 1.0);
        maSum = (double) L; pos = 0; env = 1.0;
    }
    inline double process (double r) noexcept
    {
        const double h = hold.push (r);
        env = h < env ? h : env + rel * (h - env);
        maSum += env - ma[(size_t) pos];
        ma[(size_t) pos] = env;
        if (++pos == L)
        {
            pos = 0;
            double s = 0.0;                                      // re-sum now and then: no drift
            for (double v : ma) s += v;
            maSum = s;
        }
        return std::min (1.0, maSum / L);
    }
private:
    SlidingMin hold;
    std::vector<double> ma;
    double maSum = 1.0, env = 1.0, rel = 0.001;
    int L = 1, pos = 0;
};

} // namespace ec
