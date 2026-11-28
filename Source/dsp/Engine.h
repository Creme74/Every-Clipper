// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Every Clipper engine (no JUCE): 9 clipping modes, oversampling up to 16x, optional true-peak limiter,
// stereo link, auto gain, dry/wet mix.
//
// Signal path of one Core (one mode at one oversampling factor), per host sample:
//   x * drive / ceiling = u
//   -> upsample -> clipper at the oversampled rate -> downsample
//   -> host-rate post stage (converter re-clamp, DC blocker) -> * ceiling
//   -> output limiter on the delayed audio: Envelope (per channel, Full Massage mode).
// The Engine runs two Cores to switch mode or oversampling without clicks (the new one warms up,
// then a crossfade), smooths the parameters and mixes the latency-aligned dry signal. The True peak
// option is the very last stage, after Mix, Match and Output (FinalLimiter): what leaves the plugin
// stays under the ceiling's true peak whatever the settings. Its lookahead adds 3 ms of latency, the
// same in every mode and whether it is on or off.
#pragma once
#include "Modes.h"
#include "Filters.h"
#include "Oversampler.h"
#include "Loudness.h"
#include <atomic>
#include <cstring>

namespace ec {

struct Params
{
    int mode = Hard, morphB = 0, oversampling = 4;       // oversampling: 1, 2, 4, 8, 16
    double driveDb = 0.0, ceilingDb = -1.0, character = 0.0, mix = 1.0, outputDb = 0.0;
    double stereoLink = 0.0;                             // 0 = channels independent, 1 = same gain on both
    bool autoGain = true, truePeak = false;
    bool delta = false;                                  // listen to what the clipper changes
    bool loudnessPre = false;                            // loudness meter: false = Post (the output), true = Pre
};

inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

class Core
{
public:
    static constexpr int maxCh = 2;
    static constexpr int tpDelay = TruePeakMeter::delay;

    // Lookahead of the output limiters (True peak, Envelope): 3 ms, the same in every mode.
    static int lookaheadFor (double sampleRate) { return std::max (16, (int) std::lround (0.003 * sampleRate)); }
    static int latencyFor (double sampleRate) { return Oversampler::latencyHost + tpDelay + lookaheadFor (sampleRate); }

    // Allocates: call from prepareToPlay only.
    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        nCh = std::clamp (numChannels, 1, maxCh);
        for (auto& o : os) o.prepare (1);
        L = lookaheadFor (fs);
        postDelay = L + tpDelay;
        for (auto& d : delayBuf) d.assign ((size_t) postDelay + 1, 0.0);
        tpLim.prepare (L, L + 1);
        const int holdEnv = (int) std::lround (0.020 * fs);              // about one bass period
        for (auto& e : envLim) e.prepare (L, L + 1 + holdEnv);
        configure (Hard, 0, 1);
    }

    // Does not allocate: can be called from the audio thread.
    void configure (int mode_, int morphB_, int factor_)
    {
        mode = mode_;
        morphB = morphB_;
        reqFactor = factor_;
        const int f = std::max (minOversampling (mode), factor_);
        for (int c = 0; c < maxCh; ++c) os[c].prepare (f);
        factor = os[0].getFactor();
        fsOs = fs * factor;
        dcBlock = needsDcBlock (mode, morphB);
        reset();
        lastCh = -1.0;
    }

    void reset()
    {
        for (int c = 0; c < maxCh; ++c)
        {
            os[c].reset();
            auto& s = st[c];
            s.xfLP.reset(); s.dc.reset(); s.tp.reset();
            std::fill (delayBuf[c].begin(), delayBuf[c].end(), 0.0);
            envLim[c].reset();
        }
        tpLim.reset();
        dPos = 0;
    }

    int getMode() const { return mode; }
    int getMorphB() const { return morphB; }
    int getRequestedFactor() const { return reqFactor; }
    int latency() const { return Oversampler::latencyHost + postDelay; }

    // Coefficients that depend on the character (and the rates). Called every few samples.
    void update (double ch)
    {
        if (std::abs (ch - lastCh) < 1e-4) return;
        lastCh = ch;
        auto expMap = [ch] (double a, double b) { return a * std::pow (b / a, ch); };
        for (int c = 0; c < maxCh; ++c)
        {
            auto& s = st[c];
            if (mode == LowEnd) s.xfLP.set (expMap (30.0, 250.0), fsOs);
            s.dc.set (fs);
        }
        for (auto& e : envLim) e.setRelease (timeCoef (expMap (0.010, 0.500), fs));   // Envelope release
        tpLim.setRelease (timeCoef (0.030, fs));
    }

    // One host sample. io[c]: input in, wet output out (absolute level, before auto gain).
    // g = drive (linear), ceil = ceiling (linear), ch = character, link = stereo link (0..1),
    // tpOn = true-peak limiter on.
    inline void tick (double* io, double g, double ceil, double ch, double link, bool tpOn) noexcept
    {
        double u[maxCh] = { 0.0, 0.0 };
        const double k = g / ceil;
        for (int c = 0; c < nCh; ++c) u[c] = io[c] * k;

        double up[maxCh][Oversampler::maxFactor];
        for (int c = 0; c < nCh; ++c) os[c].upsample (u[c], up[c]);
        // Stereo link: before the clipper, the quieter channel is turned down by the extra reduction the
        // louder one needs (reference: a hard clip at the ceiling). Each channel then goes through the
        // clipper as usual, so this works the same for modes with filters inside (Low end).
        const bool linked = nCh == 2 && link > 1e-4 && mode != Envelope;
        for (int i = 0; i < factor; ++i)
        {
            if (linked)
            {
                const double a0 = std::abs (up[0][i]), a1 = std::abs (up[1][i]);
                const double r0 = a0 > 1.0 ? 1.0 / a0 : 1.0, r1 = a1 > 1.0 ? 1.0 / a1 : 1.0, rm = std::min (r0, r1);
                up[0][i] *= (1.0 - link) + link * rm / r0;
                up[1][i] *= (1.0 - link) + link * rm / r1;
            }
            for (int c = 0; c < nCh; ++c) up[c][i] = osStage (c, up[c][i], ch);
        }

        double y[maxCh] = { 0.0, 0.0 };
        for (int c = 0; c < nCh; ++c)
        {
            double v = os[c].downsample (up[c]);
            auto& s = st[c];
            if (mode == Converter) v = curve::clamp1 (v);                  // the output word is clamped again
            if (dcBlock) v = s.dc.process (v);
            y[c] = v * ceil;
        }
        postStage (y, ceil, tpOn, link);
        for (int c = 0; c < nCh; ++c) io[c] = y[c];
    }

private:
    struct ChState
    {
        OnePoleLP xfLP;
        DcBlocker dc;
        TruePeakMeter tp;
    };

    inline double osStage (int c, double u, double ch) noexcept
    {
        using namespace curve;
        auto& s = st[c];
        switch (mode)
        {
            case LowEnd:
            {
                const double lo = s.xfLP.process (u), hi = u - lo;         // the low end saturates first
                return rails (0.5 * std::tanh (2.0 * lo) + hi, 0.3);
            }
            case Converter:  return clamp1 ((1.0 - ch) * u + ch * 1.25 * std::tanh (u / 1.25));
            case Envelope: return u;                                       // no clipper: see postStage
            default: return staticShape (mode, u, ch, morphB);
        }
    }

    // Output limiters, on the audio delayed by postDelay (the same delay in every mode):
    //  - Envelope: per-channel lookahead limiter driven by the true peak, gradual attack over the lookahead,
    //    20 ms hold (about one bass period) and release 10-500 ms. No clipping: the low end keeps its shape.
    //  - True peak (option): linked lookahead limiter, release 30 ms.
    inline void postStage (double* y, double ceil, bool tpOn, double link) noexcept
    {
        const int D = postDelay + 1;
        double tp[maxCh] = { 0.0, 0.0 };
        double rTp = 1.0;
        for (int c = 0; c < nCh; ++c)
        {
            delayBuf[c][(size_t) dPos] = y[c];
            tp[c] = st[c].tp.estimate (y[c]);                    // true peak around the sample tpDelay ago
            // target slightly under the ceiling: the gain changes themselves add a little true peak
            const double target = ceil * 0.9716;                // -0.25 dB
            if (tpOn && mode != Envelope && tp[c] > target) rTp = std::min (rTp, target / tp[c]);
        }
        double gEnv[maxCh] = { 1.0, 1.0 };
        if (mode == Envelope)
        {
            // Envelope already works on the true peak: with True peak on it just takes the safety margin
            const double target = tpOn ? ceil * 0.9716 : ceil;
            double r[maxCh] = { 1.0, 1.0 };
            for (int c = 0; c < nCh; ++c) r[c] = tp[c] > target ? target / tp[c] : 1.0;
            if (nCh == 2 && link > 1e-4)
            {
                const double rm = std::min (r[0], r[1]);
                for (int c = 0; c < 2; ++c) r[c] = (1.0 - link) * r[c] + link * rm;
            }
            for (int c = 0; c < nCh; ++c) gEnv[c] = envLim[c].process (r[c]);
        }
        const double gTp = tpLim.process (rTp);                 // releases back to 1 when switched off
        const int rd = (dPos + 1) % D;                           // oldest sample = postDelay samples ago
        for (int c = 0; c < nCh; ++c) y[c] = delayBuf[c][(size_t) rd] * gEnv[c] * gTp;
        dPos = rd;
    }

    double fs = 44100.0, fsOs = 44100.0;
    int nCh = 2, mode = Hard, morphB = 0, factor = 1, reqFactor = 1;
    bool dcBlock = false;
    double lastCh = -1.0;

    Oversampler os[maxCh];
    ChState st[maxCh];

    int L = 16, postDelay = 16 + tpDelay;
    std::vector<double> delayBuf[maxCh];
    LookaheadGain tpLim, envLim[maxCh];
    int dPos = 0;
};

// Last stage: linked true-peak lookahead limiter on the final output (and the delay that gives it its
// lookahead). Also carries the Delta signal through the same delay, so both stay aligned.
class FinalLimiter
{
public:
    static int lookaheadFor (double sampleRate) { return Core::lookaheadFor (sampleRate); }
    static int latencyFor (double sampleRate) { return lookaheadFor (sampleRate) + TruePeakMeter::delay; }

    void prepare (double sampleRate)
    {
        L = lookaheadFor (sampleRate);
        D = L + TruePeakMeter::delay;
        for (int c = 0; c < Core::maxCh; ++c) for (auto* v : { &out[c], &dl[c], &dr[c] }) v->assign ((size_t) D + 1, 0.0);
        lim.prepare (L, L + 1);
        lim.setRelease (timeCoef (0.030, sampleRate));
        reset();
    }
    void reset()
    {
        for (int c = 0; c < Core::maxCh; ++c)
        {
            for (auto* v : { &out[c], &dl[c], &dr[c] }) std::fill (v->begin(), v->end(), 0.0);
            tp[c].reset();
        }
        lim.reset();
        pos = 0;
    }
    int latency() const { return D; }

    // o: final output, delta: the Delta signal (or 0), dry: the dry signal aligned with o (what the bypass
    // path plays); all three replaced by their delayed versions, o and dry with the limiter's gain.
    // target: linear true-peak limit; on = True peak switched on (off: the gain releases back to 1).
    inline void process (double* o, double* delta, double* dry, int numCh, double target, bool on) noexcept
    {
        double r = 1.0;
        for (int c = 0; c < numCh; ++c)
        {
            out[c][(size_t) pos] = o[c];
            dl[c][(size_t) pos] = delta[c];
            dr[c][(size_t) pos] = dry[c];
            const double t = tp[c].estimate (o[c]);              // true peak around the sample tpDelay ago
            if (on && t > target) r = std::min (r, target / t);
        }
        const double g = lim.process (r);
        const int rd = (pos + 1) % (D + 1);                      // oldest sample = D samples ago
        for (int c = 0; c < numCh; ++c)
        {
            const double od = out[c][(size_t) rd];
            o[c] = od * g;
            delta[c] = dl[c][(size_t) rd] + (o[c] - od);         // Delta also hears what the limiter removes
            dry[c] = dr[c][(size_t) rd] * g;                     // the gain releases to 1 while bypassed
        }
        pos = rd;
    }
private:
    int L = 16, D = 32, pos = 0;
    std::vector<double> out[Core::maxCh], dl[Core::maxCh], dr[Core::maxCh];
    TruePeakMeter tp[Core::maxCh];
    LookaheadGain lim;
};

class Engine
{
public:
    // Total latency: one Core (oversampling, Envelope lookahead) plus the final true-peak stage.
    static int latencyFor (double sampleRate) { return Core::latencyFor (sampleRate) + FinalLimiter::latencyFor (sampleRate); }

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        nCh = std::clamp (numChannels, 1, Core::maxCh);
        for (auto& c : cores) c.prepare (fs, nCh);
        dryLen = Core::latencyFor (fs) + 1;
        for (auto& d : dry) d.assign ((size_t) dryLen, 0.0);
        smoothCoef = timeCoef (0.015, fs);
        matchCoef = timeCoef (0.050, fs);
        mBlockLen = std::max (1, (int) std::lround (0.1 * fs));
        for (auto& k : kDry) k.set (fs);
        for (auto& k : kWet) k.set (fs);
        loudness.prepare (fs);
        finalLim.prepare (fs);
        active = 0;
        cores[0].configure (target.mode, target.morphB, target.oversampling);
        transition = -1;
        snapSmoothers();
        cores[0].update (sCh);
        reset();
    }

    void reset()
    {
        for (auto& c : cores) c.reset();
        for (auto& d : dry) std::fill (d.begin(), d.end(), 0.0);
        dryPos = 0; drivenEnv = wetEnv = 0.0; outFade = 1.0; unbypass = -1; bypassed = false;
        finalLim.reset();
    }

    void setParams (const Params& p) { target = p; }

    // Host bypass: outputs the input delayed by the latency (keeps delay compensation right).
    // The input meter stops; the loudness meter measures what comes out.
    void processBypassed (float* const* ch, int numCh, int n)
    {
        numCh = std::min (numCh, nCh);
        const int lat = cores[active].latency();
        followLoudnessSource();
        loudness.beginBlock();
        double blockPrePeak = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const int rd = (dryPos - lat + dryLen) % dryLen;
            double o[Core::maxCh] = { 0.0, 0.0 }, z[Core::maxCh] = { 0.0, 0.0 }, d[Core::maxCh] = { 0.0, 0.0 };
            for (int c = 0; c < numCh; ++c)
            {
                dry[c][(size_t) dryPos] = ch[c][i];
                o[c] = d[c] = dry[c][(size_t) rd];
            }
            finalLim.process (o, z, d, numCh, 1.0, false);       // same delay as when processing, no limiting
            for (int c = 0; c < numCh; ++c) ch[c][i] = (float) d[c];
            loudness.push (d, numCh);
            for (int c = 0; c < numCh; ++c) blockPrePeak = std::max (blockPrePeak, std::abs (d[c]));
            dryPos = (dryPos + 1) % dryLen;
        }
        if (loudPre.load() && blockPrePeak > prePeak.load()) prePeak.store ((float) blockPrePeak);
        bypassed = true;
        outFade = 0.0;
    }

    // Bypass fade: process() with bypassRequested = true fades the output to the dry signal (as the bypass
    // path plays it) over xfadeLen samples; once faded out, the caller switches to processBypassed().
    bool fadedOut() const { return outFade <= 0.0 && unbypass < 0; }

    // Loudness (BS.1770) for the readouts: Post or Pre (below), never the Delta signal.
    float getMomentaryLufs() const  { return normalised (loudness.getMomentary()); }
    float getShortTermLufs() const  { return normalised (loudness.getShortTerm()); }
    float getIntegratedLufs() const { return normalised (loudness.getIntegrated()); }
    // Any thread: both resets happen on the audio thread at the start of the next block.
    void resetLoudness() { loudness.reset(); prePeakReset.store (true); }
    // Loudness meter source: Post = the normal output (after the final stage); Pre = the clipper's output
    // (before Mix), as if normalised to 0 dBFS sample peak: its loudness minus its highest sample peak since
    // the last reset (what an export, normalised, then measured, would read). Never the Delta signal.
    // Switching restarts the measurement.
    void followLoudnessSource()
    {
        if (target.loudnessPre != loudPre.load()) { loudPre.store (target.loudnessPre); resetLoudness(); }
        if (prePeakReset.exchange (false)) prePeak.store (0.0f);
    }
    float normalised (float lufs) const
    {
        const float pk = prePeak.load();
        if (! loudPre.load() || lufs <= LoudnessMeter::noValue || pk <= 0.0f) return lufs;
        return lufs - 20.0f * std::log10 (pk);
    }

    int getLatencySamples() const { return cores[active].latency() + finalLim.latency(); }

    // Match: measures 3 s of signal (100 ms blocks under -60 dB ignored), compares the K-weighted
    // loudness of the input with the wet signal (before Mix and Output) and publishes the difference:
    // the plugin puts it on the Output knob (takeMatchResult). setMatchDb() still applies a fixed
    // correction to the wet signal (offline tools); the plugin keeps it at 0.
    void startMatch()  { matchRequest = true; }
    void cancelMatch() { matchCancelReq = true; }
    bool isMatching() const { return matching.load(); }
    float getMatchProgress() const { return matchProgress.load(); }
    float getMatchDb() const { return matchDb.load(); }
    void setMatchDb (float db) { matchDb = db; }
    // A finished measurement, once: true and the gain (dB) that brings the wet signal to the input loudness.
    bool takeMatchResult (float& db)
    {
        if (! matchReady.exchange (false)) return false;
        db = matchResult.load();
        return true;
    }
    bool hasMatchResult() const { return matchReady.load(); }
    float getMatchResult() const { return matchResult.load(); }

    // Meters (read by the editor): peaks in linear units (input x drive per channel: the level going
    // into the clipper, like pushing a converter), clipping in dB.
    // Reset after reading.
    float fetchInPeak (int c) { return inPeak[std::clamp (c, 0, Core::maxCh - 1)].exchange (0.0f); }
    float fetchInPeak()  { return std::max (fetchInPeak (0), fetchInPeak (1)); }
    float fetchOutPeak() { return outPeak.exchange (0.0f); }
    float fetchClipDb()  { return clipDb.exchange (0.0f); }

    void process (float* const* ch, int numCh, int n, bool bypassRequested = false)
    {
        numCh = std::min (numCh, nCh);
        if (bypassed)                    // leaving bypass: restart from silence, fade in from the dry signal
        {
            bypassed = false;
            for (auto& c : cores) c.reset();
            transition = -1;
            unbypass = 0;
        }
        const Core& a = cores[active];
        if (transition < 0 && (a.getMode() != target.mode || a.getRequestedFactor() != target.oversampling
                               || (target.mode == Morph && a.getMorphB() != target.morphB)))
        {
            Core& in = cores[1 - active];
            in.configure (target.mode, target.morphB, target.oversampling);
            in.update (sCh);
            transition = 0;
            warmUp = in.latency();
        }

        const double tDrive = dbToGain (target.driveDb), tCeil = dbToGain (target.ceilingDb);
        const double tMix = target.mix, tOut = dbToGain (target.outputDb), tCh = target.character;
        const double tLink = target.stereoLink, tDelta = target.delta ? 1.0 : 0.0;
        const bool tpOn = target.truePeak;
        double blockPrePeak = 0.0;                       // loudness Pre: highest sample of this block
        float inPk[Core::maxCh] = { 0.0f, 0.0f }, outPk = 0.0f, clipPk = 0.0f;
        const double meterDecay = std::exp (-1.0 / (0.05 * fs));
        if (matchCancelReq.exchange (false)) { matching = false; matchProgress = 0.0f; }
        if (matchRequest.exchange (false))
        {
            for (auto& k : kDry) k.reset();
            for (auto& k : kWet) k.reset();
            mBlockDry = mBlockWet = mSumDry = mSumWet = 0.0; mBlockPos = 0; mBlocks = 0;
            matchProgress = 0.0f;
            matching = true;
        }
        const bool measuring = matching.load();
        const double tMatch = dbToGain (matchDb.load());
        followLoudnessSource();
        loudness.beginBlock();

        for (int i = 0; i < n; ++i)
        {
            sDrive += smoothCoef * (tDrive - sDrive);
            sCeil  += smoothCoef * (tCeil - sCeil);
            sMix   += smoothCoef * (tMix - sMix);
            sOut   += smoothCoef * (tOut - sOut);
            sCh    += smoothCoef * (tCh - sCh);
            sLink  += smoothCoef * (tLink - sLink);
            sDelta += smoothCoef * (tDelta - sDelta);
            if (std::abs (tDelta - sDelta) < 1e-4) sDelta = tDelta;
            if (std::abs (tLink - sLink) < 1e-4) sLink = tLink;
            if ((counter++ & 15) == 0) { cores[0].update (sCh); cores[1].update (sCh); }

            double x[Core::maxCh] = { 0.0, 0.0 }, w[Core::maxCh];
            for (int c = 0; c < numCh; ++c)
            {
                x[c] = ch[c][i];
                inPk[c] = std::max (inPk[c], (float) (std::abs (x[c]) * sDrive));
                w[c] = x[c];
            }
            cores[active].tick (w, sDrive, sCeil, sCh, sLink, false);   // True peak: FinalLimiter

            if (transition >= 0)
            {
                double w2[Core::maxCh] = { x[0], x[1] };
                cores[1 - active].tick (w2, sDrive, sCeil, sCh, sLink, false);
                if (transition >= warmUp)
                {
                    const double f = std::min (1.0, (transition - warmUp + 1) / (double) xfadeLen);
                    for (int c = 0; c < numCh; ++c) w[c] += f * (w2[c] - w[c]);
                    if (f >= 1.0) { active = 1 - active; transition = -1; }
                }
                if (transition >= 0) ++transition;
            }

            // Output fade (bypass), on the final output: 0 = the dry signal as the bypass path plays it,
            // 1 = processed. Leaving bypass: the restarted cores and the final stage's delay line first fill
            // up (output stays dry), then fade in. Entering bypass: fade out, then the caller switches.
            if (unbypass >= 0)
            {
                const int warm = cores[active].latency() + finalLim.latency();
                outFade = unbypass < warm ? 0.0 : std::min (1.0, (unbypass - warm + 1) / (double) xfadeLen);
                if (++unbypass >= warm + xfadeLen) { unbypass = -1; outFade = 1.0; }
                if (bypassRequested) unbypass = -1;             // bypassed again while fading in: fade back out
            }
            if (unbypass < 0)
                outFade = bypassRequested ? std::max (0.0, outFade - 1.0 / xfadeLen) : std::min (1.0, outFade + 1.0 / xfadeLen);

            const int lat = cores[active].latency();
            const int rd = (dryPos - lat + dryLen) % dryLen;
            const double ag = target.autoGain ? 1.0 / sDrive : 1.0;
            sMatch += matchCoef * (tMatch - sMatch);
            double drivenPk = 0.0, wetPk = 0.0, normal[Core::maxCh] = { 0.0, 0.0 }, dlt[Core::maxCh] = { 0.0, 0.0 },
                   dd[Core::maxCh] = { 0.0, 0.0 }, pre[Core::maxCh] = { 0.0, 0.0 };
            for (int c = 0; c < numCh; ++c)
            {
                dry[c][(size_t) dryPos] = x[c];
                const double d = dd[c] = dry[c][(size_t) rd];
                drivenPk = std::max (drivenPk, std::abs (d) * sDrive);   // aligned with the wet signal
                wetPk = std::max (wetPk, std::abs (w[c]));
                if (measuring)
                {
                    const double kd = kDry[c].process (d), kw = kWet[c].process (w[c] * ag);
                    mBlockDry += kd * kd; mBlockWet += kw * kw;
                }
                const double wet = sMix * w[c] * ag * sMatch + (1.0 - sMix) * d;
                pre[c] = w[c];                                       // loudness Pre: the clipper's output
                normal[c] = wet * sOut;
                // Delta: the output minus the same signal without clipping (drive as a plain gain), at the
                // output level: only what the clipper changed (the final limiter adds what it removes).
                dlt[c] = sMix * ag * sMatch * sOut * (w[c] - sDrive * d);
            }
            finalLim.process (normal, dlt, dd, numCh, sCeil * 0.9716, tpOn);   // -0.25 dB: gain changes add a little
            for (int c = 0; c < numCh; ++c)
            {
                double o = normal[c] + sDelta * (dlt[c] - normal[c]);
                if (outFade < 1.0)                               // bypass fade: towards the dry signal
                {
                    o = dd[c] + outFade * (o - dd[c]);
                    normal[c] = dd[c] + outFade * (normal[c] - dd[c]);
                }
                outPk = std::max (outPk, (float) std::abs (o));
                ch[c][i] = (float) o;
            }
            if (loudPre)                                         // Pre: before the output stage (fade as below)
            {
                for (int c = 0; c < numCh; ++c)
                {
                    pre[c] = dry[c][(size_t) rd] + outFade * (pre[c] - dry[c][(size_t) rd]);
                    blockPrePeak = std::max (blockPrePeak, std::abs (pre[c]));
                }
                loudness.push (pre, numCh);
            }
            else
                loudness.push (normal, numCh);                   // Post: the normal output, after the limiter
            dryPos = (dryPos + 1) % dryLen;

            if (measuring && ++mBlockPos >= mBlockLen)
            {
                const double ms = mBlockDry / (mBlockLen * numCh);
                if (ms > 1e-6) { mSumDry += mBlockDry; mSumWet += mBlockWet; ++mBlocks; }   // gate: -60 dB
                mBlockDry = mBlockWet = 0.0; mBlockPos = 0;
                matchProgress = (float) mBlocks / (float) matchBlocks;
                if (mBlocks >= matchBlocks)
                {
                    if (mSumWet > 1e-12)
                    {
                        matchResult = (float) std::clamp (10.0 * std::log10 (mSumDry / mSumWet), -24.0, 24.0);
                        matchReady = true;
                    }
                    matching = false;
                }
            }

            // clipping meter: driven input peak vs wet peak (both with a short hold), only while warm
            if (unbypass < 0)
            {
                drivenEnv = std::max (drivenPk, drivenEnv * meterDecay);
                wetEnv = std::max (wetPk, wetEnv * meterDecay);
                if (wetEnv > 1e-4 && drivenEnv > wetEnv)
                    clipPk = std::max (clipPk, (float) std::min (48.0, 20.0 * std::log10 (drivenEnv / wetEnv)));
            }
        }
        for (int c = 0; c < numCh; ++c) atomicMax (inPeak[c], inPk[c]);
        if (loudPre.load() && blockPrePeak > prePeak.load()) prePeak.store ((float) blockPrePeak);
        atomicMax (outPeak, outPk);
        atomicMax (clipDb, clipPk);
    }

private:
    static void atomicMax (std::atomic<float>& a, float v)
    {
        float cur = a.load();
        while (v > cur && ! a.compare_exchange_weak (cur, v)) {}
    }
    void snapSmoothers()
    {
        sDrive = dbToGain (target.driveDb); sCeil = dbToGain (target.ceilingDb);
        sMix = target.mix; sOut = dbToGain (target.outputDb); sCh = target.character; sLink = target.stereoLink;
        sMatch = dbToGain (matchDb.load());
        sDelta = target.delta ? 1.0 : 0.0;
    }

    double fs = 44100.0, smoothCoef = 0.01;
    int nCh = 2;
    Params target;
    std::atomic<bool> loudPre { false };
    std::atomic<float> prePeak { 0.0f };                 // loudness Pre: highest sample peak since the reset
    std::atomic<bool> prePeakReset { false };
    Core cores[2];
    int active = 0, transition = -1, warmUp = 0;
    static constexpr int xfadeLen = 512;
    unsigned counter = 0;
    double sDrive = 1, sCeil = 1, sMix = 1, sOut = 1, sCh = 0.0, sLink = 0.0, sDelta = 0.0;
    std::vector<double> dry[Core::maxCh];
    int dryLen = 1, dryPos = 0;
    double drivenEnv = 0.0, wetEnv = 0.0, outFade = 1.0;
    bool bypassed = false;
    int unbypass = -1;
    std::atomic<float> inPeak[Core::maxCh] { { 0.0f }, { 0.0f } }, outPeak { 0.0f }, clipDb { 0.0f };

    static constexpr int matchBlocks = 30;                 // 30 x 100 ms = 3 s of signal
    std::atomic<bool> matchRequest { false }, matchCancelReq { false }, matching { false };
    std::atomic<float> matchProgress { 0.0f }, matchDb { 0.0f }, matchResult { 0.0f };
    std::atomic<bool> matchReady { false };
    KWeighting kDry[Core::maxCh], kWet[Core::maxCh];
    LoudnessMeter loudness;
    FinalLimiter finalLim;
    double mBlockDry = 0, mBlockWet = 0, mSumDry = 0, mSumWet = 0, sMatch = 1.0, matchCoef = 0.001;
    int mBlockLen = 4410, mBlockPos = 0, mBlocks = 0;
};

} // namespace ec
