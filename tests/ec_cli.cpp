// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Offline renderer for the Every Clipper engine (test bench, no JUCE).
// usage: ec_cli in.f32 out.f32 [mode=N] [morphb=N] [os=1|2|4|8|16] [drive=dB] [ceiling=dB] [char=0..1]
//               [mix=0..1] [out=dB] [autogain=0|1] [truepeak=0|1] [link=0..1] [rate=Hz] [channels=1|2]
//               [block=N] [switch=SAMPLE:MODE] [match=1] [delta=0|1]
// in/out: raw interleaved float32. Prints the reported latency.
#include "Engine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: ec_cli in.f32 out.f32 [key=value...]\n"); return 1; }
    ec::Params p;
    double rate = 44100.0;
    int channels = 2, block = 512;
    long switchAt = -1; int switchMode = 0;
    bool doMatch = false;
    for (int i = 3; i < argc; ++i)
    {
        std::string a = argv[i];
        const auto eq = a.find ('=');
        if (eq == std::string::npos) continue;
        const std::string k = a.substr (0, eq), v = a.substr (eq + 1);
        const double d = std::atof (v.c_str());
        if (k == "mode") p.mode = (int) d;
        else if (k == "morphb") p.morphB = (int) d;
        else if (k == "os") p.oversampling = (int) d;
        else if (k == "drive") p.driveDb = d;
        else if (k == "ceiling") p.ceilingDb = d;
        else if (k == "char") p.character = d;
        else if (k == "mix") p.mix = d;
        else if (k == "out") p.outputDb = d;
        else if (k == "autogain") p.autoGain = d != 0.0;
        else if (k == "truepeak") p.truePeak = d != 0.0;
        else if (k == "link") p.stereoLink = d;
        else if (k == "rate") rate = d;
        else if (k == "channels") channels = (int) d;
        else if (k == "block") block = (int) d;
        else if (k == "match") doMatch = d != 0.0;
        else if (k == "delta") p.delta = d != 0.0;
        else if (k == "switch") { switchAt = std::atol (v.c_str()); switchMode = std::atoi (v.substr (v.find (':') + 1).c_str()); }
    }
    FILE* f = std::fopen (argv[1], "rb");
    if (! f) return 1;
    std::vector<float> in;
    float buf[4096];
    size_t got;
    while ((got = std::fread (buf, sizeof (float), 4096, f)) > 0) in.insert (in.end(), buf, buf + got);
    std::fclose (f);
    const long frames = (long) in.size() / channels;

    static ec::Engine e;
    e.setParams (p);
    e.prepare (rate, channels);
    std::printf ("latency %d\n", e.getLatencySamples());
    if (doMatch) e.startMatch();

    std::vector<float> chData[2];
    for (int c = 0; c < channels; ++c) chData[c].resize ((size_t) frames);
    for (long i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) chData[c][(size_t) i] = in[(size_t) (i * channels + c)];

    for (long s = 0; s < frames; s += block)
    {
        if (switchAt >= 0 && s >= switchAt) { p.mode = switchMode; e.setParams (p); switchAt = -1; }
        const int n = (int) std::min<long> (block, frames - s);
        float* ptrs[2] = { chData[0].data() + s, channels > 1 ? chData[1].data() + s : nullptr };
        e.process (ptrs, channels, n);
    }
    std::printf ("latency_end %d\n", e.getLatencySamples());
    std::printf ("match %.2f %s\n", e.getMatchResult(), e.isMatching() ? "measuring" : "done");

    FILE* o = std::fopen (argv[2], "wb");
    for (long i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) std::fwrite (&chData[c][(size_t) i], sizeof (float), 1, o);
    std::fclose (o);
    return 0;
}
