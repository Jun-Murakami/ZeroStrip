// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "GateUnit.h"

#include "../ParameterBuilder.h"
#include "ParameterIDs.h"

namespace zs
{
    namespace id = zg::id;

    GateUnit::GateUnit(State& state, int unit)
        : EffectUnit(state, unit),
          mode(parameter(id::MODE)), threshold(parameter(id::THRESHOLD)), ratio(parameter(id::RATIO)),
          range(parameter(id::RANGE_DB)), hysteresis(parameter(id::HYSTERESIS_DB)), knee(parameter(id::KNEE_DB)),
          attack(parameter(id::ATTACK_MS)), hold(parameter(id::HOLD_MS)), release(parameter(id::RELEASE_MS)),
          outputGain(parameter(id::OUTPUT_GAIN)), sidechain(parameter(id::SIDECHAIN)),
          hpfHz(parameter(id::SC_HPF_HZ)), hpfSlope(parameter(id::SC_HPF_SLOPE)),
          lpfHz(parameter(id::SC_LPF_HZ)), lpfSlope(parameter(id::SC_LPF_SLOPE)), listen(parameter(id::SC_LISTEN))
    {
    }

    void GateUnit::addParameters(ParameterBuilder& p)
    {
        const juce::StringArray slopes { "6", "12", "18", "24" };
        p.addChoice(id::MODE,          "Mode",          { "Gate", "Duck" }, 0);
        p.addFloat (id::THRESHOLD,     "Threshold",     p.linear(-80.0f, 0.0f),           -80.0f,   "dB");
        p.addFloat (id::RATIO,         "Ratio",         p.logarithmic(1.0f, 100.0f),      4.0f,     ":1");
        p.addFloat (id::RANGE_DB,      "Range",         p.linear(-80.0f, 0.0f),           -40.0f,   "dB");
        p.addFloat (id::HYSTERESIS_DB, "Hysteresis",    p.linear(0.0f, 24.0f),            6.0f,     "dB");
        p.addFloat (id::KNEE_DB,       "Knee",          p.linear(0.0f, 24.0f),            6.0f,     "dB");
        p.addFloat (id::ATTACK_MS,     "Attack",        p.logarithmic(0.01f, 500.0f),     1.0f,     "ms");
        p.addFloat (id::HOLD_MS,       "Hold",          p.logarithmic(1.0f, 2000.0f),     50.0f,    "ms");
        p.addFloat (id::RELEASE_MS,    "Release",       p.logarithmic(1.0f, 4000.0f),     100.0f,   "ms");
        p.addFloat (id::OUTPUT_GAIN,   "Output Gain",   p.linear(-24.0f, 24.0f),          0.0f,     "dB");
        p.addBool  (id::SIDECHAIN,     "Sidechain",     false);
        p.addFloat (id::SC_HPF_HZ,     "SC HPF",        p.logarithmic(10.0f, 24000.0f),   10.0f,    "Hz");
        p.addChoice(id::SC_HPF_SLOPE,  "SC HPF Slope",  slopes, 1);
        p.addFloat (id::SC_LPF_HZ,     "SC LPF",        p.logarithmic(10.0f, 24000.0f),   24000.0f, "Hz");
        p.addChoice(id::SC_LPF_SLOPE,  "SC LPF Slope",  slopes, 1);
        p.addBool  (id::SC_LISTEN,     "SC Listen",     false);
        p.addChoice(id::METERING_MODE, "Metering Mode", { "Peak", "RMS", "Momentary" }, 0);
        p.addChoice(id::DISPLAY_MODE,  "Display Mode",  { "Metering", "Waveform" }, 1);
        p.addBool  (id::BYPASS,        "Bypass",        false);
    }

    void GateUnit::updateSettings()
    {
        gate.setMode(indexOf(mode) == 1 ? zg::dsp::Gate::Mode::Duck : zg::dsp::Gate::Mode::Gate);
        gate.setThresholdDb(threshold.load());
        gate.setRatio(ratio.load());
        gate.setRangeDb(range.load());
        gate.setHysteresisDb(hysteresis.load());
        gate.setKneeDb(knee.load());
        gate.setAttackMs(attack.load());
        gate.setHoldMs(hold.load());
        gate.setReleaseMs(release.load());
        detectorFilter.setHighPass(hpfHz.load(), sidechainSlope(hpfSlope));
        detectorFilter.setLowPass (lpfHz.load(), sidechainSlope(lpfSlope));
    }

    void GateUnit::prepareDsp(double sampleRate, int /*numChannels*/, int maxBlockSize)
    {
        updateSettings();
        gate.prepare(sampleRate);
        starting = true;
        detectorFilter.prepare(sampleRate);
        listenShare.reset(sampleRate, audioutil::BypassSwitch::kFadeSeconds);
        listenShare.setCurrentAndTargetValue(isListening() ? 1.0f : 0.0f);
        detection.setSize(zg::dsp::DetectorFilter::kMaxChannels, maxBlockSize);
    }

    void GateUnit::resetDsp()
    {
        gate.reset();
        detectorFilter.reset();
    }

    void GateUnit::insertDsp()
    {
        resetDsp();
        listenShare.setCurrentAndTargetValue(isListening() ? 1.0f : 0.0f);
        // 閉じた状態から始めると、差し込んだところで音が一瞬へこむ
        starting  = true;
        hasPlayed = true;
    }

    int GateUnit::fillDetection(const Block& block, bool useSidechain)
    {
        const auto& source = useSidechain ? block.sidechain : block.buffer;
        const int numSamples = block.buffer.getNumSamples();
        if (detection.getNumSamples() < numSamples)
            detection.setSize(zg::dsp::DetectorFilter::kMaxChannels, numSamples, false, false, true);

        const int numChannels = juce::jmin(source.getNumChannels(), detection.getNumChannels());
        for (int ch = 0; ch < numChannels; ++ch)
            detection.copyFrom(ch, 0, source, ch, 0, numSamples);
        removeNonFinite(detection, numChannels, numSamples);
        if (useSidechain)
            detectorFilter.process(detection.getArrayOfWritePointers(), numChannels, numSamples);
        return numChannels;
    }

    void GateUnit::mixInDetection(juce::AudioBuffer<float>& buffer, int numDetectionChannels) noexcept
    {
        listenShare.setTargetValue(isListening() ? 1.0f : 0.0f);
        if (! listenShare.isSmoothing() && listenShare.getTargetValue() == 0.0f)
            return;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float share = listenShare.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                // モノの検出信号は両チャンネルから、検出信号が無ければ無音を出す
                const float key = numDetectionChannels > 0
                                      ? detection.getSample(juce::jmin(ch, numDetectionChannels - 1), i)
                                      : 0.0f;
                auto& sample = buffer.getWritePointer(ch)[i];
                sample += (key - sample) * share;
            }
        }
    }

    float GateUnit::processDsp(const Block& block, float* gains)
    {
        updateSettings();

        // SIDECHAIN が OFF ならメインの音で判定する。ON ならサイドチェインのバスで判定し、バスが無ければ何も下げない。
        //  Listen 中に OFF にされたときは、フェードアウトが終わるまでサイドチェインのまま続ける（先に切り替えるとクリックになる）
        const bool useSidechain = isOn(sidechain) || listenShare.getCurrentValue() > 0.0f;
        const int numDetectionChannels = fillDetection(block, useSidechain);

        // 鳴らした後の再開は、素通しだった音の続きとして始める。書き出しは、いつも閉じた状態から始める
        if (starting)
        {
            if (hasPlayed && ! block.offline)
                gate.continueFromDry();
            starting  = false;
            hasPlayed = true;
        }

        const int numSamples = block.buffer.getNumSamples();
        const float* detectL = numDetectionChannels > 0 ? detection.getReadPointer(0) : nullptr;
        const float* detectR = numDetectionChannels > 1 ? detection.getReadPointer(1) : detectL;
        const float minGain = gate.process(detectL, detectR, gains, numSamples);
        for (int ch = 0; ch < block.buffer.getNumChannels(); ++ch)
            juce::FloatVectorOperations::multiply(block.buffer.getWritePointer(ch), gains, numSamples);
        setDetectorDb(gate.getDetectorDb());

        mixInDetection(block.buffer, numDetectionChannels);
        applyGain(block.buffer, juce::Decibels::decibelsToGain(outputGain.load()));
        return minGain;
    }
} // namespace zs
