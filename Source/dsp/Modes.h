// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Mode list, labels and the memoryless transfer curves (shared by the engine and the curve display).
// All curves work on a normalised signal: u = drive * x / ceiling, output in [-1, 1] = ceiling.
#pragma once
#include <cmath>
#include <algorithm>

namespace ec {

enum Mode
{
    Converter, Hard, Soft,                            // classic
    LowEnd, Asymmetric, Envelope,                     // analog
    Foldback, SineFold, Morph,                        // exotic
    numModes
};

struct ModeInfo
{
    const char* name;
    const char* character;      // label of the Character knob
    const char* group;
    bool dynamic;               // the curve display is only the static part
    double defaultChar;         // Character on a first visit (0..1)
};

inline const ModeInfo& modeInfo (int m)
{
    static const ModeInfo info[numModes] = {
        { "Converter",  "Front end", "Classic", true,  0.5  },
        { "Hard K",     "Soft",      "Classic", false, 0.0  },   // enum Hard: hard clip (0 %) -> tanh (100 %)
        { "Soft",       "Curve",     "Classic", false, 0.5  },
        { "Low end",    "Frequency", "Analog",  true,  0.57 },   // 0.57 = 100 Hz
        { "Asymmetric 73", "Asymmetry", "Analog", false, 0.5 },
        { "Full Massage", "Release", "Analog",  true,  0.3  },   // enum Envelope; 0.3 = about 32 ms
        { "Foldback",   "Bias",      "Exotic",  false, 0.5  },
        { "Sine fold",  "Bias",      "Exotic",  false, 0.5  },
        { "Morph",      "Morph",     "Exotic",  false, 0.5  },
    };
    return info[std::clamp (m, 0, numModes - 1)];
}

// Targets for Morph (Hard -> mode B), each with its default character.
static constexpr int numMorphTargets = 4;
inline int morphTarget (int i)
{
    static const int t[numMorphTargets] = { Soft, Asymmetric, Foldback, SineFold };
    return t[std::clamp (i, 0, numMorphTargets - 1)];
}

// Lowest oversampling factor of a mode: Converter and Hard never run below 8x.
inline int minOversampling (int m)
{
    return m == Converter || m == Hard ? 8 : 1;
}

// Modes whose output carries a DC offset (removed by a 5 Hz DC blocker after the clipper).
inline bool needsDcBlock (int m, int morphB)
{
    if (m == Morph) m = morphTarget (morphB);
    return m == Asymmetric || m == Foldback || m == SineFold;
}

namespace curve {

constexpr double pi = 3.14159265358979323846;

inline double clamp1 (double u) noexcept { return u > 1.0 ? 1.0 : (u < -1.0 ? -1.0 : u); }

// Triangle fold: identity on [-1, 1], folds back beyond.
inline double tri (double v) noexcept
{
    double t = std::fmod (v + 1.0, 4.0);
    if (t < 0.0) t += 4.0;
    return t < 2.0 ? t - 1.0 : 3.0 - t;
}

// Hard clip with a quadratic knee of half-width k around the ceiling (k = 0: plain hard clip).
inline double knee (double u, double k) noexcept
{
    if (k < 1e-4) return clamp1 (u);
    const double a = std::abs (u);
    if (a <= 1.0 - k) return u;
    if (a >= 1.0 + k) return std::copysign (1.0, u);
    const double d = a - (1.0 - k);
    return std::copysign (a - d * d / (4.0 * k), u);
}

// Linear up to 1 - k, then a tanh shoulder that reaches 1 (k = 0: plain hard clip, k = 1: tanh).
// Used by Hard (k = Soft) and Low end.
inline double rails (double u, double k) noexcept
{
    if (k < 1e-4) return clamp1 (u);
    const double a = std::abs (u);
    if (a <= 1.0 - k) return u;
    return std::copysign (1.0 - k + k * std::tanh ((a - 1.0 + k) / k), u);
}

// Soft family, from the gentlest to the roundest: cubic (0) -> tanh (0.5) -> arctan (1).
inline double soft (double u, double c) noexcept
{
    const double z = std::clamp (u, -1.5, 1.5);
    const double cubic = z - 4.0 * z * z * z / 27.0;
    const double th = std::tanh (u);
    const double at = (2.0 / pi) * std::atan (pi * 0.5 * u);
    return c < 0.5 ? (1.0 - 2.0 * c) * cubic + 2.0 * c * th
                   : (2.0 - 2.0 * c) * th + (2.0 * c - 1.0) * at;
}

} // namespace curve

// Memoryless curve of the static modes. ch = character in [0, 1].
// Dynamic modes return the curve they use at rest (for the display).
inline double staticShape (int m, double u, double ch, int morphB = 0) noexcept
{
    using namespace curve;
    switch (m)
    {
        case Hard:       return rails (u, ch);                  // linear, then a tanh shoulder of width "Soft"
        case Soft:       return soft (u, ch);
        case Asymmetric: { if (u >= 0.0) return std::tanh (u); const double n = 1.0 - 0.7 * ch; return n * std::tanh (u / n); }
        case Foldback:   { const double b = 0.5 * ch; return clamp1 (tri (u + b) - tri (b)); }
        case SineFold:   { const double b = ch * pi / 4.0; return clamp1 (std::sin (u + b) - std::sin (b)); }  // slope 1 at 0
        case LowEnd:     return rails (u, 0.3);
        case Morph:
        {
            const double t = ch * ch;                           // finer control near Hard
            const int b = morphTarget (morphB);
            return (1.0 - t) * clamp1 (u) + t * staticShape (b, u, modeInfo (b).defaultChar);
        }
        default:         return clamp1 (u);                     // Converter, Envelope
    }
}

} // namespace ec
