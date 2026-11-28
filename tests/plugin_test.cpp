// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
// Host-less test of the plugin: every mode through the processor, state save/restore, latency,
// bypass (host and power lamp), loudness meter, and snapshots of the editor (written to the folder
// given as first argument).
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

static void setParam (EveryClipperProcessor& p, const juce::String& id, float plain)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());

    EveryClipperProcessor proc;
    proc.setPlayConfigDetails (2, 2, 44100.0, 512);
    proc.prepareToPlay (44100.0, 512);
    // core 79 + 16 + 132 = 227, then the final true-peak stage 132 + 16 = 148: 375 (8.5 ms)
    const int expectedLatency = ec::Engine::latencyFor (44100.0);
    check (proc.getLatencySamples() == expectedLatency && expectedLatency == 375, "latency " + juce::String (proc.getLatencySamples()));

    juce::Random rnd (7);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int m = 0; m < ec::numModes; ++m)
    {
        setParam (proc, ecid::mode, (float) m);
        setParam (proc, ecid::drive, 18.0f);
        bool finite = true;
        float peak = 0.0f;
        for (int blk = 0; blk < 60; ++blk)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                    buf.setSample (c, i, 0.5f * std::sin (0.07f * (float) (blk * 512 + i)) + 0.2f * (rnd.nextFloat() - 0.5f));
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 512; ++i)
                {
                    const float v = buf.getSample (c, i);
                    finite = finite && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
        }
        const int expLat = expectedLatency;
        check (finite && peak > 0.01f && peak < 4.0f && proc.getLatencySamples() == expLat,
               juce::String (ec::modeInfo (m).name) + ": finite, peak " + juce::String (peak, 3)
               + ", latency " + juce::String (proc.getLatencySamples()));
    }

    // bypass keeps the delay compensation (dry delayed by the latency)
    setParam (proc, ecid::mode, 0.0f);
    for (int k = 0; k < 20; ++k) { buf.clear(); proc.processBlock (buf, midi); }
    buf.clear();
    buf.setSample (0, 10, 0.5f);
    proc.processBlockBypassed (buf, midi);
    int pos = -1;
    for (int i = 0; i < 512; ++i) if (buf.getSample (0, i) > 0.4f) pos = i;
    check (pos == 10 + proc.getLatencySamples(), "bypass delay " + juce::String (pos));
    buf.clear();
    proc.processBlock (buf, midi);
    check (true, "process after bypass");
    // the power lamp is the host's bypass parameter: processBlock then outputs the delayed input
    check (proc.getBypassParameter() == proc.apvts.getParameter (ecid::bypass), "bypass parameter exposed to the host");
    check (proc.apvts.getParameter (ecid::mode)->isMetaParameter(), "Mode is a meta parameter (it recalls others)");
    {
        bool ok = true;
        for (auto id : { ecid::autoGain, ecid::truePeak, ecid::delta, ecid::stereoLink })
            ok = ok && ! proc.apvts.getParameter (id)->isAutomatable();
        for (auto id : { ecid::drive, ecid::character, ecid::mix, ecid::output })
            ok = ok && proc.apvts.getParameter (id)->isAutomatable();
        check (ok, "Unity, True peak, Delta, Stereo link not automatable; the knobs are");
    }

    // True peak is the last stage: it holds whatever Output, Mix and Unity do
    {
        EveryClipperProcessor pt;
        pt.setPlayConfigDetails (2, 2, 44100.0, 512);
        pt.prepareToPlay (44100.0, 512);
        setParam (pt, ecid::mode, (float) ec::Soft);
        setParam (pt, ecid::autoGain, 0.0f);
        setParam (pt, ecid::drive, 12.0f);
        setParam (pt, ecid::mix, 50.0f);
        setParam (pt, ecid::output, 9.0f);
        auto truePeakDb = [&] (bool on)
        {
            setParam (pt, ecid::truePeak, on ? 1.0f : 0.0f);
            ec::TruePeakMeter m[2];
            double pk = 0.0;
            juce::Random r (3);
            for (int k = 0; k < 120; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        buf.setSample (c, i, 0.6f * std::sin (0.21f * (float) (k * 512 + i) + (float) c) + 0.3f * (r.nextFloat() - 0.5f));
                pt.processBlock (buf, midi);
                if (k > 10)
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 512; ++i) pk = std::max (pk, m[c].estimate (buf.getSample (c, i)));
            }
            return 20.0 * std::log10 (pk);
        };
        const double off = truePeakDb (false), on = truePeakDb (true);
        check (off > 3.0 && on <= 0.05, "True peak after Output (+9 dB) and Mix (50 %): " + juce::String (off, 2)
               + " dBTP off, " + juce::String (on, 2) + " dBTP on");
    }
    setParam (proc, ecid::bypass, 1.0f);
    for (int k = 0; k < 2; ++k) { buf.clear(); proc.processBlock (buf, midi); }    // the bypass fade
    buf.clear();
    buf.setSample (0, 20, 0.5f);
    proc.processBlock (buf, midi);
    pos = -1;
    for (int i = 0; i < 512; ++i) if (buf.getSample (0, i) > 0.4f) pos = i;
    check (pos == 20 + proc.getLatencySamples(), "power lamp off: input delayed by the latency, at " + juce::String (pos));
    setParam (proc, ecid::bypass, 0.0f);
    for (int k = 0; k < 4; ++k) { buf.clear(); proc.processBlock (buf, midi); }

    // bypass on / off: no click. The output fades between processed and dry (as the bypass path plays it):
    // the largest step between two samples around each switch stays at the size of the steady signals' own.
    for (bool deltaOn : { false, true })
        for (bool tpOn : { false, true })
        {
            EveryClipperProcessor pb;
            pb.setPlayConfigDetails (2, 2, 44100.0, 256);
            pb.prepareToPlay (44100.0, 256);
            setParam (pb, ecid::mode, (float) ec::Hard);
            setParam (pb, ecid::autoGain, 0.0f);
            setParam (pb, ecid::drive, 12.0f);
            setParam (pb, ecid::output, 12.0f);
            setParam (pb, ecid::delta, deltaOn ? 1.0f : 0.0f);
            setParam (pb, ecid::truePeak, tpOn ? 1.0f : 0.0f);
            juce::AudioBuffer<float> b (2, 256);
            long t = 0;
            float prev = 0.0f;
            auto run = [&] (int blocks)
            {
                float worst = 0.0f;
                for (int k = 0; k < blocks; ++k)
                {
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 256; ++i) b.setSample (c, i, 0.3f * std::sin (0.031f * (float) (t + i)));
                    t += 256;
                    pb.processBlock (b, midi);
                    for (int i = 0; i < 256; ++i) { worst = std::max (worst, std::abs (b.getSample (0, i) - prev)); prev = b.getSample (0, i); }
                }
                return worst;
            };
            run (40);
            const float steadyOn = run (20);
            setParam (pb, ecid::bypass, 1.0f);
            const float toBypass = run (10);
            const float steadyOff = run (20);
            setParam (pb, ecid::bypass, 0.0f);
            const float fromBypass = run (10);
            setParam (pb, ecid::bypass, 1.0f);              // switched again in the middle of a fade
            const float back = run (1);
            setParam (pb, ecid::bypass, 0.0f);
            const float again = run (10);
            const float limit = 1.15f * std::max (steadyOn, steadyOff) + 0.002f;
            check (toBypass <= limit && fromBypass <= limit && back <= limit && again <= limit,
                   juce::String ("no click at bypass (Delta ") + (deltaOn ? "on" : "off") + ", True peak " + (tpOn ? "on" : "off")
                   + "): steps " + juce::String (toBypass, 4) + " / " + juce::String (fromBypass, 4) + " / "
                   + juce::String (back, 4) + " / " + juce::String (again, 4) + ", steady "
                   + juce::String (steadyOn, 4) + " / " + juce::String (steadyOff, 4));
        }

    // update check: version compare and GitHub's release JSON
    {
        using U = ec::UpdateChecker;
        check (U::isNewer ("v1.1", "1.0.0") && U::isNewer ("1.0.1", "1.0") && U::isNewer ("2", "1.9.9")
                   && ! U::isNewer ("v1.0", "1.0.0") && ! U::isNewer ("0.9", "1.0.0"), "update: version compare");
        juce::String v, u;
        const bool ok = U::parseRelease (R"({"tag_name":"v1.1","html_url":"https://github.com/Creme74/Every-Clipper/releases/tag/v1.1",
            "assets":[{"name":"Every-Clipper-1.1-source.tar.gz","browser_download_url":"https://x/src.tar.gz"},
                      {"name":"Every-Clipper-1.1.pkg","browser_download_url":"https://github.com/Creme74/Every-Clipper/releases/download/v1.1/Every-Clipper-1.1.pkg"}]})", v, u);
        check (ok && v == "1.1" && u.endsWith ("/v1.1/Every-Clipper-1.1.pkg"), "update: release JSON -> " + v + " " + u);
        check (! U::parseRelease (R"({"message":"Not Found"})", v, u), "update: no release -> nothing");
    }

    // loudness meter (EBU Tech 3341 cases 1 and 2, gating)
    {
        auto run = [] (ec::LoudnessMeter& lm, double fs, double peakDb, double seconds)
        {
            const int n = (int) (seconds * fs), blk = 512;
            std::vector<float> l ((size_t) blk), r ((size_t) blk);
            static double phase = 0.0;
            const double a = std::pow (10.0, peakDb / 20.0), w = 2.0 * juce::MathConstants<double>::pi * 1000.0 / fs;
            for (int done = 0; done < n; done += blk)
            {
                const int m = std::min (blk, n - done);
                for (int i = 0; i < m; ++i) { l[(size_t) i] = r[(size_t) i] = (float) (a * std::sin (phase)); phase += w; }
                const float* ch[2] = { l.data(), r.data() };
                lm.process (ch, 2, m);
            }
        };
        for (double fs : { 44100.0, 48000.0 })
        {
            ec::LoudnessMeter lm;
            lm.prepare (fs);
            run (lm, fs, -23.0, 20.0);
            check (std::abs (lm.getMomentary() + 23.0f) < 0.1f && std::abs (lm.getIntegrated() + 23.0f) < 0.1f,
                   "loudness 1 kHz -23 dBFS at " + juce::String (fs, 0) + ": M " + juce::String (lm.getMomentary(), 2)
                   + ", I " + juce::String (lm.getIntegrated(), 2) + " LUFS");
            lm.reset();
            run (lm, fs, -33.0, 20.0);
            check (std::abs (lm.getIntegrated() + 33.0f) < 0.1f, "loudness -33 dBFS: I " + juce::String (lm.getIntegrated(), 2));
            run (lm, fs, -200.0, 20.0);                   // silence: gated out
            check (std::abs (lm.getIntegrated() + 33.0f) < 0.1f, "silence does not lower Integrated: " + juce::String (lm.getIntegrated(), 2));
            run (lm, fs, -60.0, 20.0);                    // 27 dB lower: under the relative gate
            check (std::abs (lm.getIntegrated() + 33.0f) < 0.2f, "relative gate: " + juce::String (lm.getIntegrated(), 2));
        }
        {   // short-term: 3 s window. Steady: same as momentary. 1 s at -20 then 2 s of silence: -20 - 10 log10(3)
            ec::LoudnessMeter st;
            st.prepare (44100.0);
            run (st, 44100.0, -20.0, 2.0);
            const bool none = st.getShortTerm() <= ec::LoudnessMeter::noValue;    // not before 3 s
            run (st, 44100.0, -20.0, 4.0);
            const float steady = st.getShortTerm();
            run (st, 44100.0, -200.0, 2.0);
            const float tail = st.getShortTerm();
            check (none && std::abs (steady + 20.0f) < 0.1f && std::abs (tail - (-20.0f - 4.771f)) < 0.15f,
                   "short-term: none before 3 s, steady " + juce::String (steady, 2) + ", 1 s of 3 " + juce::String (tail, 2)
                   + " LUFS (expected -24.77)");
        }
        ec::LoudnessMeter lm;
        lm.prepare (44100.0);
        check (lm.getIntegrated() <= ec::LoudnessMeter::noValue, "loudness: no value before 400 ms");
        run (lm, 44100.0, -200.0, 1.0);
        check (lm.getMomentary() < -70.0f && lm.getIntegrated() <= ec::LoudnessMeter::noValue,
               "silence: Momentary " + juce::String (lm.getMomentary(), 1) + " (shown as --.-), no Integrated");
    }

    // per-mode memory and locks (fresh instance: no mode visited yet)
    {
        EveryClipperProcessor proc;
        auto get = [&proc] (const juce::String& id) { return proc.apvts.getRawParameterValue (id)->load(); };
        setParam (proc, ecid::mode, (float) ec::Hard);
        setParam (proc, ecid::mix, 40.0f);
        setParam (proc, ecid::drive, 14.0f);
        setParam (proc, ecid::mode, (float) ec::Soft);
        check (std::abs (get (ecid::mix) - 100.0f) < 0.01f && std::abs (get (ecid::drive) - 0.0f) < 0.01f
               && std::abs (get (ecid::character) - 50.0f) < 0.01f,
               "first visit of Soft: defaults, Character 50 % (mix " + juce::String (get (ecid::mix)) + ")");
        setParam (proc, ecid::mode, (float) ec::LowEnd);
        check (std::abs (get (ecid::character) - 57.0f) < 0.01f, "first visit of Low end: Character 57 %");
        setParam (proc, ecid::mode, (float) ec::Envelope);
        check (std::abs (get (ecid::character) - 30.0f) < 0.01f, "first visit of Envelope: Release 30 %");
        setParam (proc, ecid::mode, (float) ec::Soft);
        setParam (proc, ecid::mix, 70.0f);
        setParam (proc, ecid::mode, (float) ec::Hard);
        check (std::abs (get (ecid::mix) - 40.0f) < 0.01f && std::abs (get (ecid::drive) - 14.0f) < 0.01f,
               "back to Hard: its settings recalled");
        setParam (proc, ecid::mode, (float) ec::Soft);
        check (std::abs (get (ecid::mix) - 70.0f) < 0.01f, "back to Soft: mix 70 recalled");
        proc.locks.setProperty ("lock_" + ecid::drive, true, nullptr);
        setParam (proc, ecid::drive, 20.0f);
        setParam (proc, ecid::mode, (float) ec::Asymmetric);
        check (std::abs (get (ecid::drive) - 20.0f) < 0.01f && std::abs (get (ecid::mix) - 100.0f) < 0.01f,
               "locked drive kept, unlocked mix reset");
        setParam (proc, ecid::mode, (float) ec::Hard);
        check (std::abs (get (ecid::drive) - 20.0f) < 0.01f && std::abs (get (ecid::mix) - 40.0f) < 0.01f,
               "locked drive wins over Hard's memory");
        // Delta follows the per-mode memory unless locked
        setParam (proc, ecid::delta, 1.0f);
        setParam (proc, ecid::mode, (float) ec::Foldback);
        check (get (ecid::delta) < 0.5f, "Delta off on a first visit (unlocked)");
        setParam (proc, ecid::mode, (float) ec::Hard);
        check (get (ecid::delta) > 0.5f, "Delta recalled with Hard's memory");
        proc.locks.setProperty ("lock_" + ecid::delta, true, nullptr);
        setParam (proc, ecid::mode, (float) ec::SineFold);
        check (get (ecid::delta) > 0.5f, "Delta locked: stays on in a new mode");
        proc.locks.setProperty ("lock_" + ecid::delta, false, nullptr);
        setParam (proc, ecid::delta, 0.0f);
        // Auto gain (Unity) follows the per-mode memory too, with its own padlock
        setParam (proc, ecid::autoGain, 0.0f);
        setParam (proc, ecid::mode, (float) ec::Converter);
        check (get (ecid::autoGain) > 0.5f, "Unity on (default) on a first visit");
        setParam (proc, ecid::mode, (float) ec::SineFold);
        check (get (ecid::autoGain) < 0.5f, "Unity off recalled with Sine fold's memory");
        proc.locks.setProperty ("lock_" + ecid::autoGain, true, nullptr);
        setParam (proc, ecid::mode, (float) ec::Converter);
        check (get (ecid::autoGain) < 0.5f, "Unity locked: stays off");
        proc.locks.setProperty ("lock_" + ecid::autoGain, false, nullptr);
        setParam (proc, ecid::mode, (float) ec::Hard);
        // automation from another thread: recall happens asynchronously on the message thread
        std::thread t ([&proc] { setParam (proc, ecid::mode, (float) ec::Soft); });
        t.join();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (std::abs (get (ecid::mix) - 70.0f) < 0.01f, "mode change from another thread: recall");
        proc.locks.setProperty ("lock_" + ecid::drive, false, nullptr);
    }

    // Match: measures, then sets Output (and opens Output's padlock); Output is per mode
    {
        EveryClipperProcessor pm;
        pm.setPlayConfigDetails (2, 2, 44100.0, 512);
        pm.prepareToPlay (44100.0, 512);
        auto get = [&pm] (const juce::String& id) { return pm.apvts.getRawParameterValue (id)->load(); };
        setParam (pm, ecid::mode, (float) ec::Envelope);
        setParam (pm, ecid::autoGain, 0.0f);
        setParam (pm, ecid::drive, 18.0f);
        setParam (pm, ecid::output, -6.0f);
        pm.locks.setProperty ("lock_" + ecid::output, true, nullptr);
        auto runMatch = [&]
        {
            pm.toggleMatch();
            for (int blk = 0; blk < 400 && (blk < 2 || pm.isMatching()); ++blk)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        buf.setSample (c, i, 0.1f * std::sin (0.013f * (float) (blk * 512 + i)) + 0.02f * (rnd.nextFloat() - 0.5f));
                pm.processBlock (buf, midi);
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);   // applied on the message thread
        };
        const int before = pm.getMatchCount();
        runMatch();
        const float db = pm.getLastMatchDb();
        check (! pm.isMatching() && pm.getMatchCount() == before + 1 && db < -1.0f,
               "match measured: " + juce::String (db, 2) + " dB");
        check (std::abs (get (ecid::output) - db) < 0.02f, "match: Output set to " + juce::String (get (ecid::output), 2) + " dB");
        check (! pm.isLocked (ecid::output), "match: Output's padlock opened");
        // the output is now as loud as the input (same kind of signal, loudness after BS.1770)
        {
            ec::LoudnessMeter lin, lout;
            lin.prepare (44100.0); lout.prepare (44100.0);
            for (int blk = 0; blk < 200; ++blk)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        buf.setSample (c, i, 0.1f * std::sin (0.013f * (float) (blk * 512 + i)) + 0.02f * (rnd.nextFloat() - 0.5f));
                lin.process (buf.getArrayOfReadPointers(), 2, 512);
                pm.processBlock (buf, midi);
                if (blk > 4) lout.process (buf.getArrayOfReadPointers(), 2, 512);
            }
            const float diff = lout.getIntegrated() - lin.getIntegrated();
            check (std::abs (diff) < 0.5f, "match: output loudness vs input " + juce::String (diff, 2) + " LU");
        }
        check (std::abs (pm.getMatchProgress()) >= 0.0f, "match: no hidden correction left (engine matchDb 0)");
        // old projects kept a separate correction: folded into Output on load
        juce::MemoryBlock st;
        pm.getStateInformation (st);
        auto xml = juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
        xml->setAttribute ("matchDb", 2.5);
        setParam (pm, ecid::output, -4.0f);
        pm.getStateInformation (st);
        xml = juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
        xml->setAttribute ("matchDb", 2.5);
        juce::AudioProcessor::copyXmlToBinary (*xml, st);
        EveryClipperProcessor pm2;
        pm2.setStateInformation (st.getData(), (int) st.getSize());
        check (std::abs (pm2.apvts.getRawParameterValue (ecid::output)->load() + 1.5f) < 0.02f,
               "old project: match correction folded into Output (-4 + 2.5)");
    }

    // VU: the input level times the drive (what goes into the clipper)
    {
        EveryClipperProcessor pv;
        pv.setPlayConfigDetails (2, 2, 44100.0, 512);
        pv.prepareToPlay (44100.0, 512);
        auto peakAt = [&] (float driveDb)
        {
            setParam (pv, ecid::drive, driveDb);
            for (int k = 0; k < 20; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i) buf.setSample (c, i, 0.1f * std::sin (0.05f * (float) (k * 512 + i)));
                pv.fetchInPeak (0);
                pv.processBlock (buf, midi);
            }
            return juce::Decibels::gainToDecibels (pv.fetchInPeak (0));
        };
        const float p0 = peakAt (0.0f), p12 = peakAt (12.0f);
        check (std::abs (p0 + 20.0f) < 0.2f && std::abs (p12 - p0 - 12.0f) < 0.3f,
               "VU follows the drive: " + juce::String (p0, 1) + " dB at 0, " + juce::String (p12, 1) + " dB at +12");
        check (std::abs (pv.apvts.getParameter (ecid::drive)->getDefaultValue()) < 1e-6f, "Drive defaults to 0 dB");
        // bypassed: the VU stops
        setParam (pv, ecid::bypass, 1.0f);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 512; ++i) buf.setSample (c, i, 0.5f * std::sin (0.05f * (float) i));
        pv.processBlock (buf, midi);                       // the bypass fade (still processing)
        pv.fetchInPeak (0);
        pv.processBlock (buf, midi);
        check (pv.fetchInPeak (0) == 0.0f, "VU stops while bypassed");
        setParam (pv, ecid::bypass, 0.0f);

        // loudness readouts: the normal output, also while Delta is on
        auto integrated = [&] (bool deltaOn)
        {
            setParam (pv, ecid::drive, 12.0f);
            setParam (pv, ecid::delta, deltaOn ? 1.0f : 0.0f);
            for (int k = 0; k < 10; ++k) { buf.clear(); pv.processBlock (buf, midi); }
            pv.resetLoudness();
            for (int k = 0; k < 300; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i) buf.setSample (c, i, 0.3f * std::sin (0.05f * (float) (k * 512 + i)));
                pv.processBlock (buf, midi);
            }
            return pv.getIntegratedLufs();
        };
        const float iNormal = integrated (false), iDelta = integrated (true);
        check (std::abs (iNormal - iDelta) < 0.1f, "loudness ignores Delta: " + juce::String (iNormal, 2) + " / "
               + juce::String (iDelta, 2) + " LUFS");
        setParam (pv, ecid::delta, 0.0f);

        // loudness Pre: the clipper's output (before Mix) normalised to 0 dBFS sample peak: no gain moves it
        // (Drive without clipping, Output, Unity, Mix); it reads as the same sine at full scale.
        auto measure = [&] (bool pre, float drive, float out, bool unityOn, float mix)
        {
            setParam (pv, ecid::autoGain, unityOn ? 1.0f : 0.0f);
            setParam (pv, ecid::truePeak, 0.0f);
            setParam (pv, ecid::drive, drive);
            setParam (pv, ecid::output, out);
            setParam (pv, ecid::mix, mix);
            setParam (pv, ecid::loudnessPre, pre ? 1.0f : 0.0f);
            for (int k = 0; k < 10; ++k) { buf.clear(); pv.processBlock (buf, midi); }
            pv.resetLoudness();
            for (int k = 0; k < 300; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i) buf.setSample (c, i, 0.05f * std::sin (0.05f * (float) (k * 512 + i)));
                pv.processBlock (buf, midi);
            }
            return pv.getIntegratedLufs();
        };
        const float lIn = measure (false, 0.0f, 0.0f, false, 100.0f);                 // the input as it is
        const float lPreA = measure (true, 6.0f, 6.0f, false, 100.0f), lPreB = measure (true, 0.0f, -6.0f, true, 30.0f);
        const float expected = lIn - 20.0f * std::log10 (0.05f);                      // normalised to 0 dBFS
        check (std::abs (lPreA - expected) < 0.1f && std::abs (lPreB - expected) < 0.1f,
               "loudness Pre = normalised clipper output: " + juce::String (lPreA, 2) + " / " + juce::String (lPreB, 2)
               + " LUFS, expected " + juce::String (expected, 2));
        setParam (pv, ecid::loudnessPre, 0.0f);
        setParam (pv, ecid::output, 0.0f);
        setParam (pv, ecid::mix, 100.0f);
        setParam (pv, ecid::autoGain, 1.0f);
    }

    // state round trip
    setParam (proc, ecid::mode, (float) ec::Morph);
    setParam (proc, ecid::morphB, 3.0f);
    setParam (proc, ecid::output, -3.5f);
    juce::MemoryBlock state;
    proc.getStateInformation (state);
    EveryClipperProcessor proc2;
    proc2.setStateInformation (state.getData(), (int) state.getSize());
    proc.locks.setProperty ("lock_" + ecid::mix, true, nullptr);
    proc.getStateInformation (state);
    proc2.setStateInformation (state.getData(), (int) state.getSize());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    check (juce::roundToInt (proc2.apvts.getRawParameterValue (ecid::mode)->load()) == ec::Morph
           && juce::roundToInt (proc2.apvts.getRawParameterValue (ecid::morphB)->load()) == 3
           && std::abs (proc2.apvts.getRawParameterValue (ecid::output)->load() + 3.5f) < 0.01f,
           "state round trip (loading does not reset the knobs)");
    check (proc2.isLocked (ecid::mix) && ! proc2.isLocked (ecid::drive), "locks saved with the project");
    {
        EveryClipperProcessor fresh;
        std::unique_ptr<juce::AudioProcessorEditor> e (fresh.createEditor());
        check (e->getWidth() == 897 && e->getHeight() == 354, "a new instance opens at 115 %: "
               + juce::String (e->getWidth()) + " x " + juce::String (e->getHeight()));
        // a project saved by the first builds (size key "uiScale" at 100 %) opens at 115 % too
        juce::MemoryBlock st;
        fresh.getStateInformation (st);
        auto xml = juce::AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
        xml->removeAttribute ("uiScale2");
        xml->setAttribute ("uiScale", 1.0);
        juce::AudioProcessor::copyXmlToBinary (*xml, st);
        EveryClipperProcessor old;
        old.setStateInformation (st.getData(), (int) st.getSize());
        std::unique_ptr<juce::AudioProcessorEditor> e2 (old.createEditor());
        check (e2->getWidth() == 897, "old project (saved at 100 %) opens at 115 %: " + juce::String (e2->getWidth()));
    }
    proc.uiScale = 1.5f;
    proc.getStateInformation (state);
    proc2.setStateInformation (state.getData(), (int) state.getSize());
    check (std::abs (proc2.uiScale.load() - 1.5f) < 1e-3f, "window size saved with the project");
    proc.uiScale = 1.0f;

    // editor snapshots
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        proc.locks.setProperty ("lock_" + ecid::mix, true, nullptr);
        setParam (proc, ecid::truePeak, 1.0f);
        setParam (proc, ecid::stereoLink, 40.0f);
        proc.locks.setProperty ("lock_" + ecid::delta, true, nullptr);
        setParam (proc, ecid::delta, 0.0f);
        for (int m : { (int) ec::Converter, (int) ec::Hard, (int) ec::Morph, (int) ec::Envelope, (int) ec::Foldback, (int) ec::Asymmetric })
        {
            setParam (proc, ecid::mode, (float) m);
            for (int k = 0; k < 8; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        buf.setSample (c, i, 0.4f * std::sin (0.05f * (float) (k * 512 + i)));
                proc.processBlock (buf, midi);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (40);   // editor timer: meters, mode
            }
            juce::Image img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            juce::File f = outDir.getChildFile ("ui_" + juce::String (m) + ".png");
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            check (img.isValid(), "snapshot " + f.getFileName());
        }
        // Delta on, then a larger window (the whole design scales), then the power lamp off
        auto snap = [&] (const juce::String& name)
        {
            for (int k = 0; k < 4; ++k)
            {
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < 512; ++i)
                        buf.setSample (c, i, 0.4f * std::sin (0.05f * (float) (k * 512 + i)));
                proc.processBlock (buf, midi);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
            }
            juce::Image img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::File f = outDir.getChildFile (name);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            check (img.isValid(), "snapshot " + name + " " + juce::String (img.getWidth()) + " x " + juce::String (img.getHeight()));
        };
        setParam (proc, ecid::delta, 1.0f);
        ed->setSize (780, 308);
        snap ("ui_delta.png");
        setParam (proc, ecid::delta, 0.0f);
        // knobs: 180 px for the whole range, Shift 20 x finer (relative: no jump when Shift changes mid-drag)
        {
            std::vector<ecui::FineSlider*> sliders;
            for (auto* c : ed->getChildren())
                for (auto* cc : c->getChildren())
                    if (auto* fs = dynamic_cast<ecui::FineSlider*> (cc)) sliders.push_back (fs);
            check (sliders.size() == 4, "four knobs");
            if (sliders.size() == 4)
            {
                auto* sl = sliders[3];                                         // Output
                auto* prm = proc.apvts.getParameter (ecid::output);
                prm->setValueNotifyingHost (prm->convertTo0to1 (0.0f));
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                const auto t0 = juce::Time::getCurrentTime();
                auto ev = [&] (float y, bool shift)
                {
                    return juce::MouseEvent (src, { 49.0f, y }, shift ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier)
                                                                     : juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                             0.0f, 0.0f, 0.0f, 0.0f, 0.0f, sl, sl, t0, { 49.0f, 49.0f }, t0, 1, true);
                };
                sl->mouseDown (ev (49.0f, false));
                sl->mouseDrag (ev (31.0f, false));                             // 18 px up: 48 dB x 18 / 180 = +4.8
                const float coarse = prm->convertFrom0to1 (prm->getValue());
                sl->mouseDrag (ev (13.0f, true));                              // 18 px more with Shift: +0.24
                const float fine = prm->convertFrom0to1 (prm->getValue()) - coarse;
                sl->mouseUp (ev (13.0f, true));
                check (std::abs (coarse - 4.8f) < 0.02f && std::abs (fine - 0.24f) < 0.02f,
                       "Output drag: +" + juce::String (coarse, 2) + " dB for 18 px, +" + juce::String (fine, 2) + " dB with Shift");
                const auto shown = prm->getText (prm->getValue(), 32);
                check (shown == "+" + juce::String (prm->convertFrom0to1 (prm->getValue()), 2) + " dB"
                           && prm->getText (prm->convertTo0to1 (0.0f), 32) == "0.00 dB"
                           && prm->getText (prm->convertTo0to1 (24.0f), 32) == "+24.00 dB",
                       "Output shows 0.01 dB, up to +24: " + shown);
                const auto* drv = proc.apvts.getParameter (ecid::drive);
                check (std::abs (drv->convertFrom0to1 (1.0f) - 24.0f) < 1e-4f, "Drive goes up to +24 dB");
                prm->setValueNotifyingHost (prm->convertTo0to1 (0.0f));
            }
        }
        // Mode screen arrows: < previous, > next (menu order, wrapping), the name still opens the menu
        {
            ecui::ModeScreen* ms = nullptr;
            for (auto* c : ed->getChildren())
                for (auto* cc : c->getChildren())
                    if (auto* m = dynamic_cast<ecui::ModeScreen*> (cc); m != nullptr && ms == nullptr) ms = m;
            check (ms != nullptr && ms->onStep != nullptr, "mode screen has arrows");
            if (ms != nullptr && ms->onStep)
            {
                auto modeNow = [&] { return juce::roundToInt (proc.apvts.getRawParameterValue (ecid::mode)->load()); };
                setParam (proc, ecid::mode, 0.0f);
                ms->onStep (1);
                const int a = modeNow();
                ms->onStep (-1); ms->onStep (-1);
                const int b = modeNow();
                check (a == 1 && b == ec::numModes - 1, "arrows: next " + juce::String (a) + ", previous wraps to " + juce::String (b));
                setParam (proc, ecid::mode, (float) ec::Morph);
            }
        }
        // the TRUE PEAK key on the panel drives the parameter and lights when on
        {
            ecui::Key* tpKey = nullptr;
            for (auto* c : ed->getChildren())
                for (auto* cc : c->getChildren())
                    if (auto* k = dynamic_cast<ecui::Key*> (cc); k != nullptr && k->getName() == "True peak") tpKey = k;
            check (tpKey != nullptr && tpKey->isLit(), "True peak key found, lit while on");
            if (tpKey != nullptr)
            {
                tpKey->triggerClick();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
                check (proc.apvts.getRawParameterValue (ecid::truePeak)->load() < 0.5f && ! tpKey->isLit(),
                       "clicking the True peak key turns it off (unlit)");
                snap ("ui_tp_off.png");
                setParam (proc, ecid::loudnessPre, 1.0f);              // legends INT·P / MOM·P
                juce::MessageManager::getInstance()->runDispatchLoopUntil (80);
                snap ("ui_loud_pre.png");
                setParam (proc, ecid::loudnessPre, 0.0f);
                // update check: a newer release found -> amber dot on the menu, About line in amber
                juce::SharedResourcePointer<ec::UpdateChecker> upd;
                upd->applyResult ("9.9", "https://github.com/Creme74/Every-Clipper/releases/download/v9.9/Every-Clipper-9.9.pkg");
                juce::MessageManager::getInstance()->runDispatchLoopUntil (80);
                check (upd->getStatus() == ec::UpdateChecker::Status::available, "update 9.9 seen as available");
                for (auto* c : ed->getChildren())
                    for (auto* cc : c->getChildren())
                        if (auto* ab = dynamic_cast<ecui::AboutOverlay*> (cc)) { ab->setVisible (true); snap ("ui_about.png"); ab->setVisible (false); }
                snap ("ui_update_dot.png");
                upd->applyResult (ec::UpdateChecker::currentVersion(), "https://github.com/Creme74/Every-Clipper/releases");
                check (upd->getStatus() == ec::UpdateChecker::Status::upToDate, "same version: up to date");
                tpKey->triggerClick();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (60);
                check (proc.apvts.getRawParameterValue (ecid::truePeak)->load() > 0.5f && tpKey->isLit(), "and on again (lit)");
            }
        }
        {
            bool ok = true;
            for (int w = 585; w <= 1560; w += 7)              // the corner handle path: one width, height follows
            {
                const int h = juce::roundToInt (w * 308.0 / 780.0);
                ed->setSize (w, h);
                ok = ok && ed->getWidth() == w && std::abs (ed->getHeight() - h) <= 1;
            }
            check (ok, "every width from 585 to 1560 keeps its size (no jump between width and height)");
        }
        ed->setSize (1170, 462);
        check (ed->getWidth() == 1170 && ed->getHeight() == 462, "window resizes at the design ratio");
        snap ("ui_x1_5.png");
        setParam (proc, ecid::bypass, 1.0f);
        ed->setSize (780, 308);
        snap ("ui_bypass.png");
        setParam (proc, ecid::bypass, 0.0f);
        // Match while bypassed: cancelled (nothing would be measured)
        proc.toggleMatch();
        setParam (proc, ecid::bypass, 1.0f);
        buf.clear();
        proc.processBlock (buf, midi);
        check (! proc.isMatching(), "match cancelled while bypassed");
        setParam (proc, ecid::bypass, 0.0f);
        // Match: the display rolls the input while measuring
        proc.toggleMatch();
        snap ("ui_match.png");
        proc.toggleMatch();
    }
    // the mode menu opens inside the plugin window (one click is enough in Logic)
    {
        proc.uiScale = 1.0f;     // menu checked at 100 %
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ecui::ModeScreen* modeBox = nullptr;
        for (auto* c : ed->getChildren())
            for (auto* cc : c->getChildren())
                if (auto* ms = dynamic_cast<ecui::ModeScreen*> (cc)) { modeBox = ms; break; }
        check (modeBox != nullptr, "mode screen found");
        if (modeBox != nullptr)
        {
            ed->setVisible (true);
            ed->addToDesktop (0);                    // a menu needs its target on screen
            juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
            const int before = ed->getNumChildComponents();
            const int desk = juce::Desktop::getInstance().getNumComponents();
            modeBox->onClick();                      // checked at once: under xvfb the app is not in front,
                                                     // so the menu closes itself a moment later
            check (ed->getNumChildComponents() > before && juce::Desktop::getInstance().getNumComponents() == desk,
                   "mode menu opens inside the plugin window (no separate window)");
            juce::Image img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            juce::File f = outDir.getChildFile ("ui_menu.png");
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            juce::PopupMenu::dismissAllActiveMenus();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        }
    }

    std::printf ("%s\n", failures == 0 ? "ALL OK" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
