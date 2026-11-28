// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Anotr Fuckn Plugn
#include "PluginProcessor.h"
#include "PluginEditor.h"

const juce::StringArray& EveryClipperProcessor::modeNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray s;
        for (int m = 0; m < ec::numModes; ++m) s.add (ec::modeInfo (m).name);
        return s;
    }();
    return names;
}

const juce::StringArray& EveryClipperProcessor::morphNames()
{
    static const juce::StringArray names = []
    {
        juce::StringArray s;
        for (int i = 0; i < ec::numMorphTargets; ++i) s.add (ec::modeInfo (ec::morphTarget (i)).name);
        return s;
    }();
    return names;
}

const juce::StringArray& EveryClipperProcessor::knobIds()
{
    static const juce::StringArray ids { ecid::drive, ecid::character, ecid::mix, ecid::output };
    return ids;
}

juce::AudioProcessorValueTreeState::ParameterLayout EveryClipperProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto dbText = [] (float v, int) { return (v > 0.0f ? "+" : "") + String (v, 1) + " dB"; };
    auto dbText2 = [] (float v, int) { return (v >= 0.005f ? "+" : "") + String (v, 2) + " dB"; };   // Output: 0.01 dB
    auto pctText = [] (float v, int) { return String (roundToInt (v)) + " %"; };

    // Meta parameter: changing the mode recalls other parameters (per-mode memory). Declared so hosts and
    // auval know those changes are expected (AU flag kAudioUnitParameterFlag_IsGlobalMeta).
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ecid::mode, 1 }, "Mode", modeNames(), 0,
                                                         AudioParameterChoiceAttributes().withMeta (true)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ecid::morphB, 1 }, "Mode B", morphNames(), 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ecid::drive, 1 }, "Drive",
        NormalisableRange<float> (0.0f, 24.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ecid::character, 1 }, "Character",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,          // default of Hard (Knee 0 %)
        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (pctText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ecid::mix, 1 }, "Mix",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f,
        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (pctText)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ecid::output, 1 }, "Output",
        NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction (dbText2)));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ecid::oversampling, 1 }, "Oversampling",
        StringArray { "Off", "2x", "4x", "8x", "16x" }, 2));
    // Not offered for automation (user, 2026-11-27): Unity, True peak, Delta, Stereo link. Still saved with
    // the project. (Mode is a meta parameter, which Logic does not offer for automation either.)
    const auto noAuto = AudioParameterBoolAttributes().withAutomatable (false);
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ecid::autoGain, 1 }, "Auto gain", true, noAuto));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ecid::truePeak, 1 }, "True peak", false, noAuto));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ecid::delta, 1 }, "Delta", false, noAuto));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ecid::stereoLink, 1 }, "Stereo link",
        NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (pctText).withAutomatable (false)));
    // Loudness readouts: Post (the output, default) or Pre (clipper output, normalised). Not automatable.
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ecid::loudnessPre, 1 }, "Loudness Pre", false, noAuto));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ecid::bypass, 1 }, "Bypass", false));
    return { p.begin(), p.end() };
}

EveryClipperProcessor::EveryClipperProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "EveryClipper", createLayout())
{
    pMode = apvts.getRawParameterValue (ecid::mode);
    pMorphB = apvts.getRawParameterValue (ecid::morphB);
    pDrive = apvts.getRawParameterValue (ecid::drive);
    pChar = apvts.getRawParameterValue (ecid::character);
    pMix = apvts.getRawParameterValue (ecid::mix);
    pOutput = apvts.getRawParameterValue (ecid::output);
    pOs = apvts.getRawParameterValue (ecid::oversampling);
    pAuto = apvts.getRawParameterValue (ecid::autoGain);
    pTruePeak = apvts.getRawParameterValue (ecid::truePeak);
    pLink = apvts.getRawParameterValue (ecid::stereoLink);
    pDelta = apvts.getRawParameterValue (ecid::delta);
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (ecid::bypass));
    setLatencySamples (ec::Engine::latencyFor (44100.0));
    for (auto& id : knobIds()) locks.setProperty ("lock_" + id, false, nullptr);
    locks.setProperty ("lock_" + ecid::delta, false, nullptr);
    locks.setProperty ("lock_" + ecid::autoGain, false, nullptr);
    currentMode = juce::roundToInt (pMode->load());
    apvts.addParameterListener (ecid::mode, this);
}

EveryClipperProcessor::~EveryClipperProcessor()
{
    apvts.removeParameterListener (ecid::mode, this);
    cancelPendingUpdate();
}

// The mode can change from the interface (message thread) or from automation (any thread).
void EveryClipperProcessor::parameterChanged (const juce::String&, float newValue)
{
    if (juce::roundToInt (newValue) == currentMode.load()) return;
    if (juce::MessageManager::existsAndIsCurrentThread()) switchMode (juce::roundToInt (newValue));
    else triggerAsyncUpdate();
}

void EveryClipperProcessor::handleAsyncUpdate()
{
    switchMode (juce::roundToInt (pMode->load()));
    float db;
    if (engine.takeMatchResult (db)) applyMatch (db);
}

// Match result -> Output knob (the measurement leaves Output out, so this is the Output value itself).
void EveryClipperProcessor::applyMatch (float db)
{
    locks.setProperty ("lock_" + ecid::output, false, nullptr);      // Match opens Output's padlock
    auto* prm = apvts.getParameter (ecid::output);
    const float v = prm->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, db));
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (v);
    prm->endChangeGesture();
    lastMatchDb = db;
    ++matchCount;
}

void EveryClipperProcessor::switchMode (int newMode)
{
    const int old = currentMode.load();
    newMode = juce::jlimit (0, ec::numModes - 1, newMode);
    if (newMode == old) return;

    auto& ids = knobIds();
    auto& leaving = memory[(size_t) juce::jlimit (0, ec::numModes - 1, old)];
    for (int i = 0; i < ids.size(); ++i) leaving.values[i] = apvts.getRawParameterValue (ids[i])->load();
    leaving.values[sMorphB] = pMorphB->load();
    leaving.values[sDelta] = pDelta->load();
    leaving.values[sAuto] = pAuto->load();
    leaving.valid = true;
    currentMode = newMode;
    engine.cancelMatch();

    const auto& entering = memory[(size_t) newMode];
    auto apply = [this, newMode] (const juce::String& id, float plain, bool fromMemory)
    {
        auto* prm = apvts.getParameter (id);
        if (! fromMemory && id == ecid::character)           // each mode has its own Character default
            plain = (float) ec::modeInfo (newMode).defaultChar * 100.0f, fromMemory = true;
        const float v = fromMemory ? prm->convertTo0to1 (plain) : prm->getDefaultValue();
        if (std::abs (prm->getValue() - v) < 1e-7f) return;
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (v);
        prm->endChangeGesture();
    };
    for (int i = 0; i < ids.size(); ++i)
        if (! isLocked (ids[i])) apply (ids[i], entering.values[i], entering.valid);
    apply (ecid::morphB, entering.values[sMorphB], entering.valid);
    if (! isLocked (ecid::delta)) apply (ecid::delta, entering.values[sDelta], entering.valid);
    if (! isLocked (ecid::autoGain)) apply (ecid::autoGain, entering.values[sAuto], entering.valid);
}

bool EveryClipperProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

ec::Params EveryClipperProcessor::readParams() const
{
    ec::Params p;
    p.mode = juce::jlimit (0, ec::numModes - 1, juce::roundToInt (pMode->load()));
    p.morphB = juce::jlimit (0, ec::numMorphTargets - 1, juce::roundToInt (pMorphB->load()));
    p.driveDb = pDrive->load();
    p.ceilingDb = 0.0;                        // fixed (Ceiling was the same control as Drive, inverted)
    p.character = pChar->load() / 100.0;
    p.mix = pMix->load() / 100.0;
    p.outputDb = pOutput->load();
    static const int factors[] = { 1, 2, 4, 8, 16 };
    p.oversampling = factors[juce::jlimit (0, 4, juce::roundToInt (pOs->load()))];
    p.autoGain = pAuto->load() > 0.5f;
    p.truePeak = pTruePeak->load() > 0.5f;
    p.stereoLink = pLink->load() / 100.0;
    p.delta = pDelta->load() > 0.5f;
    p.loudnessPre = apvts.getRawParameterValue (ecid::loudnessPre)->load() > 0.5f;
    return p;
}

void EveryClipperProcessor::syncLatency()
{
    const int lat = engine.getLatencySamples();
    if (lat != getLatencySamples()) setLatencySamples (lat);
}

void EveryClipperProcessor::prepareToPlay (double sampleRate, int)
{
    preparedChannels = juce::jlimit (1, 2, getTotalNumOutputChannels());
    engine.setParams (readParams());
    engine.prepare (sampleRate, preparedChannels);
    rollFifo.reset();
    rollPhase = 0.0; rollPeak = 0.0f;
    syncLatency();
}

// Integrated loudness restarts when the host starts playing.
void EveryClipperProcessor::followTransport()
{
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            playing = pos->getIsPlaying();
    if (playing && ! wasPlaying) engine.resetLoudness();
    wasPlaying = playing;
}

void EveryClipperProcessor::pushRoll (const juce::AudioBuffer<float>& buffer, int numCh)
{
    const double step = rollRate / getSampleRate();
    const int n = buffer.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        float v = buffer.getSample (0, i);
        if (numCh > 1) v = 0.5f * (v + buffer.getSample (1, i));
        if (std::abs (v) > std::abs (rollPeak)) rollPeak = v;
        rollPhase += step;
        if (rollPhase >= 1.0)
        {
            rollPhase -= 1.0;
            const auto w = rollFifo.write (1);
            if (w.blockSize1 > 0) rollBuf[(size_t) w.startIndex1] = rollPeak;   // full: drop (editor closed)
            rollPeak = 0.0f;
        }
    }
}

int EveryClipperProcessor::readRoll (float* dest, int maxCount)
{
    const auto r = rollFifo.read (juce::jmin (maxCount, rollFifo.getNumReady()));
    int k = 0;
    r.forEach ([&] (int index) { dest[k++] = rollBuf[(size_t) index]; });
    return k;
}

void EveryClipperProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());
    const int numCh = juce::jmin (buffer.getNumChannels(), preparedChannels);
    if (numCh <= 0) return;
    pushRoll (buffer, numCh);
    engine.setParams (readParams());                     // e.g. the loudness source can change while bypassed
    followTransport();
    engine.processBypassed (buffer.getArrayOfWritePointers(), numCh, buffer.getNumSamples());
}

void EveryClipperProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());
    const int numCh = juce::jmin (buffer.getNumChannels(), preparedChannels);
    if (numCh <= 0) return;
    const bool bypass = bypassParam != nullptr && bypassParam->get();   // the lamp (or the host's bypass) is off
    if (bypass && engine.isMatching()) engine.cancelMatch();            // nothing to measure while bypassed
    if (bypass && engine.fadedOut())
    {
        juce::MidiBuffer none;
        processBlockBypassed (buffer, none);
        return;
    }
    pushRoll (buffer, numCh);
    engine.setParams (readParams());
    followTransport();
    // entering bypass: keep processing while the output fades to the dry signal (no click), then bypass
    engine.process (buffer.getArrayOfWritePointers(), numCh, buffer.getNumSamples(), bypass);
    if (engine.hasMatchResult()) triggerAsyncUpdate();   // applied to Output on the message thread
    syncLatency();
}

juce::AudioProcessorEditor* EveryClipperProcessor::createEditor()
{
    return new EveryClipperEditor (*this);
}

void EveryClipperProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName (locks.getType()), nullptr);
    state.appendChild (locks.createCopy(), nullptr);
    state.setProperty ("uiScale2", uiScale.load(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void EveryClipperProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            const auto savedLocks = tree.getChildWithName (locks.getType());
            if (savedLocks.isValid())
            {
                locks.copyPropertiesFrom (savedLocks, nullptr);   // same tree: the padlocks stay bound
                tree.removeChild (savedLocks, nullptr);
            }
            // The loaded knob values belong to the loaded mode: no recall for this change.
            for (auto* child : xml->getChildIterator())
                if (child->getStringAttribute ("id") == ecid::mode)
                    currentMode = juce::roundToInt (child->getDoubleAttribute ("value"));
            for (auto& m : memory) m.valid = false;
            engine.cancelMatch();
            engine.setMatchDb (0.0f);
            // projects saved before 2026-11-27 kept the Match correction apart: fold it into Output
            const float oldMatch = (float) (double) tree.getProperty ("matchDb", 0.0);
            tree.removeProperty ("matchDb", nullptr);
            // "uiScale2": sizes saved since the 115 % default. The older "uiScale" (saved at 100 % by the first
            // builds) is ignored, so those projects open at the new default too.
            uiScale = (float) juce::jlimit (0.75, 2.0, (double) tree.getProperty ("uiScale2", (double) defaultUiScale));
            tree.removeProperty ("uiScale2", nullptr);
            tree.removeProperty ("uiScale", nullptr);
            apvts.replaceState (tree);
            if (std::abs (oldMatch) > 1e-6f)
            {
                auto* prm = apvts.getParameter (ecid::output);
                prm->setValueNotifyingHost (prm->convertTo0to1 (juce::jlimit (-24.0f, 24.0f,
                                            prm->convertFrom0to1 (prm->getValue()) + oldMatch)));
            }
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EveryClipperProcessor();
}
