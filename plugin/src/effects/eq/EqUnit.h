// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include "../EffectUnit.h"
#include "ParameterIDs.h"
#include "dsp/Analyzer.h"
#include "dsp/Equalizer.h"

#include <array>

namespace zs
{
    class ParameterBuilder;

    // ZeroEQ の processBlock と同じ処理（11 バンド）
    class EqUnit final : public EffectUnit
    {
    public:
        EqUnit(State& state, int unit);
        static void addParameters(ParameterBuilder& builder);

        bool hasWaveform() const noexcept override { return false; }
        Spectrum getSpectrum() const noexcept override;

    protected:
        void  prepareDsp(double sampleRate, int numChannels, int maxBlockSize) override;
        void  resetDsp() override;
        float processDsp(const Block& block, float* gains) override;
        void  tapInput(const Block& block) override;
        void  tapOutput(const Block& block) override;
        void  updateViewedData() override;

    private:
        struct Band
        {
            std::atomic<float> *on, *type, *freq, *gain, *q, *slope;
        };

        void updateBands() noexcept;
        // ANALYZER_MODE: 0 = Off、1 = Pre、2 = Post、3 = Pre+Post
        bool analyzes(int side) const noexcept { return (juce::jlimit(0, 3, indexOf(analyzerMode)) & side) != 0; }

        std::array<Band, ze::id::kNumBands> bands {};
        std::atomic<float> &outputGain, &analyzerMode;

        ze::dsp::Equalizer equalizer;
        ze::dsp::Analyzer preAnalyzer, postAnalyzer;
        // メッセージスレッドだけが触る
        std::array<float, ze::dsp::Analyzer::kNumDisplayBins> preSpectrum {}, postSpectrum {};
        juce::uint32 preGeneration = 0, postGeneration = 0;
    };
} // namespace zs
