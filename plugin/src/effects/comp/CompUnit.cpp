// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "CompUnit.h"

#include "../ParameterBuilder.h"
#include "ParameterIDs.h"

#include <cmath>

namespace zs
{
    namespace id = zc::id;

    CompUnit::CompUnit(State& state, int unit)
        : EffectUnit(state, unit),
          threshold(parameter(id::THRESHOLD)), ratio(parameter(id::RATIO)), knee(parameter(id::KNEE_DB)),
          attack(parameter(id::ATTACK_MS)), release(parameter(id::RELEASE_MS)), outputGain(parameter(id::OUTPUT_GAIN)),
          autoMakeup(parameter(id::AUTO_MAKEUP)), mode(parameter(id::MODE)), sidechain(parameter(id::SIDECHAIN)),
          hpfHz(parameter(id::SC_HPF_HZ)), hpfSlope(parameter(id::SC_HPF_SLOPE)),
          lpfHz(parameter(id::SC_LPF_HZ)), lpfSlope(parameter(id::SC_LPF_SLOPE))
    {
    }

    void CompUnit::addParameters(ParameterBuilder& p)
    {
        const juce::StringArray slopes { "6", "12", "18", "24" };
        p.addFloat (id::THRESHOLD,     "Threshold",     p.linear(-80.0f, 0.0f),         0.0f,     "dB");
        p.addBool  (id::SIDECHAIN,     "Sidechain",     false);
        p.addFloat (id::SC_HPF_HZ,     "SC HPF",        p.logarithmic(10.0f, 24000.0f), 10.0f,    "Hz");
        p.addChoice(id::SC_HPF_SLOPE,  "SC HPF Slope",  slopes, 1);
        p.addFloat (id::SC_LPF_HZ,     "SC LPF",        p.logarithmic(10.0f, 24000.0f), 24000.0f, "Hz");
        p.addChoice(id::SC_LPF_SLOPE,  "SC LPF Slope",  slopes, 1);
        p.addFloat (id::RATIO,         "Ratio",         p.logarithmic(1.0f, 100.0f),    1.0f,     ":1");
        p.addFloat (id::KNEE_DB,       "Knee",          p.linear(0.0f, 24.0f),          6.0f,     "dB");
        p.addFloat (id::ATTACK_MS,     "Attack",        p.logarithmic(0.1f, 500.0f),    10.0f,    "ms");
        p.addFloat (id::RELEASE_MS,    "Release",       p.logarithmic(0.1f, 2000.0f),   100.0f,   "ms");
        p.addFloat (id::OUTPUT_GAIN,   "Output Gain",   p.linear(-24.0f, 24.0f),        0.0f,     "dB");
        p.addBool  (id::AUTO_MAKEUP,   "Auto Makeup",   false);
        p.addChoice(id::MODE,          "Mode",          { "VCA", "Opto", "FET", "Vari-Mu" }, 0);
        p.addChoice(id::METERING_MODE, "Metering Mode", { "Peak", "RMS", "Momentary" }, 0);
        p.addChoice(id::DISPLAY_MODE,  "Display Mode",  { "Metering", "Waveform" }, 0);
        p.addBool  (id::BYPASS,        "Bypass",        false);
    }

    void CompUnit::updateSettings()
    {
        compressor.setThresholdDb(clamped(threshold, -80.0f, 0.0f, 0.0f));
        compressor.setRatio(clamped(ratio, 1.0f, 100.0f, 1.0f));
        compressor.setKneeDb(clamped(knee, 0.0f, 24.0f, 6.0f));
        compressor.setAttackMs(clamped(attack, 0.1f, 500.0f, 10.0f));
        compressor.setReleaseMs(clamped(release, 0.1f, 2000.0f, 100.0f));
        compressor.setMode(static_cast<zc::dsp::Compressor::Mode>(juce::jlimit(0, 3, indexOf(mode))));
        detectorFilter.setHighPass(hpfHz.load(), sidechainSlope(hpfSlope));
        detectorFilter.setLowPass (lpfHz.load(), sidechainSlope(lpfSlope));
    }

    void CompUnit::prepareDsp(double sampleRate, int numChannels, int maxBlockSize)
    {
        compressor.prepare(sampleRate, numChannels);
        detectorFilter.prepare(sampleRate, zc::dsp::DetectorFilter::kMaxChannels, maxBlockSize);
        updateSettings();
        detection.setSize(zc::dsp::DetectorFilter::kMaxChannels, maxBlockSize);
    }

    void CompUnit::resetDsp()
    {
        compressor.reset();
        detectorFilter.reset();
    }

    float CompUnit::processDsp(const Block& block, float* gains)
    {
        updateSettings();

        // サイドチェインが ON でもバスが無ければ、無音で判定する（= 何も下げない）
        const bool useSidechain = isOn(sidechain);
        const int numKeyChannels = useSidechain ? juce::jmin(block.sidechain.getNumChannels(), detection.getNumChannels()) : 0;
        const int numSamples = block.buffer.getNumSamples();
        juce::AudioBuffer<float> key;
        if (numKeyChannels > 0)
        {
            if (detection.getNumSamples() < numSamples)
                detection.setSize(detection.getNumChannels(), numSamples, false, false, true);
            for (int ch = 0; ch < numKeyChannels; ++ch)
                detection.copyFrom(ch, 0, block.sidechain, ch, 0, numSamples);
            // 使う範囲だけを指す（メモリは確保しない）
            key.setDataToReferTo(detection.getArrayOfWritePointers(), numKeyChannels, numSamples);
            removeNonFinite(key, numKeyChannels, numSamples);
            detectorFilter.processBlock(key);
        }

        const float minGain = compressor.processBlock(block.buffer, numKeyChannels > 0 ? &key : nullptr, gains, useSidechain);

        // Auto Makeup は半分だけ補う（全部戻すと、0 dBFS のピークがそのまま戻って張り付く）。Output Gain はその上の微調整
        const float thresholdDb = clamped(threshold, -80.0f, 0.0f, 0.0f);
        const float ratioValue  = clamped(ratio, 1.0f, 100.0f, 1.0f);
        const float makeupDb    = isOn(autoMakeup) ? -thresholdDb * (1.0f - 1.0f / ratioValue) * 0.5f : 0.0f;
        applyGain(block.buffer, std::pow(10.0f, (makeupDb + clamped(outputGain, -24.0f, 24.0f, 0.0f)) / 20.0f));
        return minGain;
    }
} // namespace zs
