// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/Engine.h"
#include "dsp/Loudness.h"
#include <array>

namespace ecid
{
    // Ceiling was removed from the parameters on 2026-11-27 (fixed at 0 dB, see DECISIONS.md).
    static const juce::String mode = "mode", morphB = "morphB", drive = "drive",
                              character = "character", mix = "mix", output = "output",
                              oversampling = "oversampling", autoGain = "autoGain",
                              truePeak = "truePeak", stereoLink = "stereoLink", delta = "delta",
                              loudnessPre = "loudnessPre", bypass = "bypass";
}

class EveryClipperProcessor : public juce::AudioProcessor,
                              private juce::AudioProcessorValueTreeState::Listener,
                              private juce::AsyncUpdater
{
public:
    EveryClipperProcessor();
    ~EveryClipperProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    // The power lamp: also the host's bypass (Logic's bypass button and the lamp stay in sync).
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Every Clipper"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // Meters for the editor (peaks since the last call; clipping in dB).
    float fetchInPeak (int ch) { return engine.fetchInPeak (ch); }
    float fetchInPeak()  { return engine.fetchInPeak(); }
    float fetchOutPeak() { return engine.fetchOutPeak(); }
    float fetchClipDb()  { return engine.fetchClipDb(); }

    // Loudness (BS.1770 / EBU R128), LUFS; ec::LoudnessMeter::noValue before the first 400 ms (3 s for
    // short-term). Post (the
    // normal output) or Pre (the clipper's output normalised to 0 dBFS sample peak), never the Delta signal. Integrated restarts on
    // resetLoudness(), when the host starts playing and when the source changes.
    float getMomentaryLufs() const  { return engine.getMomentaryLufs(); }
    float getShortTermLufs() const  { return engine.getShortTermLufs(); }
    float getIntegratedLufs() const { return engine.getIntegratedLufs(); }
    void resetLoudness() { engine.resetLoudness(); }

    // Input signal for the Match animation (the display rolls it like an oscilloscope): one value per
    // 1/300 s (the sample with the largest magnitude, mono), read by the editor.
    static constexpr double rollRate = 300.0;
    int readRoll (float* dest, int maxCount);

    // Editor size, saved with the project (scale of the 780 x 308 design). Opens at 115 %.
    static constexpr float defaultUiScale = 1.15f;
    std::atomic<float> uiScale { defaultUiScale };

    static const juce::StringArray& modeNames();
    static const juce::StringArray& morphNames();

    // Knobs that follow the mode: when the mode changes, each unlocked knob takes the value last used
    // in the new mode during this session (or its default on a first visit); a locked knob keeps its value.
    // Mode B (Morph) is remembered too, and Delta and Auto gain (each with its own lock).
    // Locks are saved with the project, the per-mode memory is not.
    static const juce::StringArray& knobIds();
    juce::ValueTree locks { "Locks" };      // properties lock_<paramId> (bool), bound to the padlocks
    bool isLocked (const juce::String& paramId) const { return (bool) locks.getProperty ("lock_" + paramId, false); }

    // Match: 3 s loudness measurement, then the Output knob is set to the gain that brings the output to
    // the input loudness (its padlock is opened if it was closed). Click while measuring cancels.
    void toggleMatch()  { if (engine.isMatching()) engine.cancelMatch(); else engine.startMatch(); }
    bool isMatching() const { return engine.isMatching(); }
    float getMatchProgress() const { return engine.getMatchProgress(); }
    float getLastMatchDb() const { return lastMatchDb.load(); }
    int getMatchCount() const { return matchCount.load(); }       // goes up each time a result is applied

private:
    void parameterChanged (const juce::String& paramId, float newValue) override;
    void handleAsyncUpdate() override;
    void switchMode (int newMode);           // message thread only
    void applyMatch (float db);              // message thread only
    // knobIds(), then morphB, delta, autoGain
    enum { sMorphB = 4, sDelta, sAuto, sCount };
    struct Snapshot { bool valid = false; float values[sCount] {}; };
    std::array<Snapshot, ec::numModes> memory;
    std::atomic<int> currentMode { 0 };     // mode the current knob values belong to

    ec::Params readParams() const;
    void syncLatency();
    void followTransport();
    void pushRoll (const juce::AudioBuffer<float>&, int numCh);
    ec::Engine engine;
    juce::AudioParameterBool* bypassParam = nullptr;
    bool wasPlaying = false;
    std::atomic<float> lastMatchDb { 0.0f };
    std::atomic<int> matchCount { 0 };
    juce::AbstractFifo rollFifo { 4096 };
    std::array<float, 4096> rollBuf {};
    double rollPhase = 0.0;
    float rollPeak = 0.0f;
    int preparedChannels = 0;
    std::atomic<float>* pMode = nullptr; std::atomic<float>* pMorphB = nullptr; std::atomic<float>* pDrive = nullptr;
    std::atomic<float>* pChar = nullptr; std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pOutput = nullptr; std::atomic<float>* pOs = nullptr; std::atomic<float>* pAuto = nullptr;
    std::atomic<float>* pTruePeak = nullptr; std::atomic<float>* pLink = nullptr; std::atomic<float>* pDelta = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EveryClipperProcessor)
};
