// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "EqUnit.h"

#include "../ParameterBuilder.h"

#include <algorithm>
#include <cmath>

namespace zs
{
    namespace id = ze::id;

    EqUnit::EqUnit(State& state, int unit)
        : EffectUnit(state, unit), outputGain(parameter(id::OUTPUT_GAIN)), analyzerMode(parameter(id::ANALYZER_MODE))
    {
        for (int i = 0; i < id::kNumBands; ++i)
            bands[static_cast<size_t>(i)] = { &parameter(id::bandOnID(i)),   &parameter(id::bandTypeID(i)),
                                              &parameter(id::bandFreqID(i)), &parameter(id::bandGainID(i)),
                                              &parameter(id::bandQID(i)),    &parameter(id::bandSlopeID(i)) };
        preSpectrum.fill(-120.0f);
        postSpectrum.fill(-120.0f);
    }

    void EqUnit::addParameters(ParameterBuilder& p)
    {
        p.addBool      (id::BYPASS,            "Bypass", false);
        p.addFloat     (id::OUTPUT_GAIN,       "Output Gain", p.linear(-24.0f, 24.0f), 0.0f, "dB");
        p.addChoice    (id::ANALYZER_MODE,     "Analyzer", { "Off", "Pre", "Post", "Pre+Post" }, 3);
        p.addViewBool  (id::BOTTOM_PANEL_OPEN, "Bottom Panel Open", true);
        p.addViewChoice(id::EQ_DB_RANGE,       "EQ dB Range",
                        { "+/-3 dB", "+/-6 dB", "+/-12 dB", "+/-24 dB", "+/-32 dB" }, 2);

        const juce::StringArray types { "Bell", "LowShelf", "HighShelf", "HighPass", "LowPass", "Notch" };
        const juce::StringArray slopes { "6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
        for (int i = 0; i < id::kNumBands; ++i)
        {
            const auto def = id::defaultFor(i);
            const auto name = "Band " + juce::String(i + 1);
            p.addBool  ({ id::bandOnID(i), 1 },    name + " On",    def.on);
            p.addChoice({ id::bandTypeID(i), 1 },  name + " Type",  types, def.typeIdx);
            p.addFloat ({ id::bandFreqID(i), 1 },  name + " Freq",  p.logarithmic(20.0f, 20000.0f), def.freqHz, "Hz");
            p.addFloat ({ id::bandGainID(i), 1 },  name + " Gain",  p.linear(-32.0f, 32.0f), 0.0f, "dB");
            p.addFloat ({ id::bandQID(i), 1 },     name + " Q",     p.logarithmic(0.1f, 18.0f), def.q);
            p.addChoice({ id::bandSlopeID(i), 1 }, name + " Slope", slopes, def.slopeIdx);
        }
    }

    void EqUnit::updateBands() noexcept
    {
        for (int i = 0; i < id::kNumBands; ++i)
        {
            const auto& band = bands[static_cast<size_t>(i)];
            ze::dsp::Equalizer::BandSpec spec;
            spec.on     = isOn(*band.on);
            spec.type   = static_cast<ze::dsp::Equalizer::Type>(juce::jlimit(0, 5, indexOf(*band.type)));
            spec.freqHz = clamped(*band.freq, 20.0f, 20000.0f, 1000.0f);
            spec.gainDb = clamped(*band.gain, -32.0f, 32.0f, 0.0f);
            spec.q      = clamped(*band.q, 0.1f, 18.0f, 1.0f);
            spec.slopeDbPerOct = id::slopeIdxToDbPerOct(juce::jlimit(0, 5, indexOf(*band.slope)));
            equalizer.setBand(i, spec);
        }
    }

    void EqUnit::prepareDsp(double sampleRate, int numChannels, int maxBlockSize)
    {
        equalizer.prepare(sampleRate, numChannels, maxBlockSize);
        updateBands();
        preAnalyzer.prepare(sampleRate, maxBlockSize);
        postAnalyzer.prepare(sampleRate, maxBlockSize);
    }

    void EqUnit::resetDsp() { equalizer.reset(); }

    float EqUnit::processDsp(const Block& block, float* gains)
    {
        updateBands();
        equalizer.processBlock(block.buffer);
        applyGain(block.buffer, std::pow(10.0f, clamped(outputGain, -24.0f, 24.0f, 0.0f) / 20.0f));
        std::fill_n(gains, block.buffer.getNumSamples(), 1.0f);
        return 1.0f;
    }

    void EqUnit::tapInput(const Block& block)
    {
        if (analyzes(1))
            preAnalyzer.pushBlock(block.buffer);
    }

    void EqUnit::tapOutput(const Block& block)
    {
        if (analyzes(2))
            postAnalyzer.pushBlock(block.buffer);
    }

    void EqUnit::updateViewedData()
    {
        if (preAnalyzer.drainAndCompute(preSpectrum.data()))
            ++preGeneration;
        if (postAnalyzer.drainAndCompute(postSpectrum.data()))
            ++postGeneration;
    }

    EffectUnit::Spectrum EqUnit::getSpectrum() const noexcept
    {
        return { preSpectrum.data(), postSpectrum.data(), static_cast<int>(preSpectrum.size()), preGeneration, postGeneration };
    }
} // namespace zs
