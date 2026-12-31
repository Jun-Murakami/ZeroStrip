// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include "../EffectUnit.h"
#include "dsp/Compressor.h"
#include "dsp/DetectorFilter.h"

namespace zs
{
    class ParameterBuilder;

    // ZeroComp の processBlock と同じ処理
    class CompUnit final : public EffectUnit
    {
    public:
        CompUnit(State& state, int unit);
        static void addParameters(ParameterBuilder& builder);

    protected:
        void  prepareDsp(double sampleRate, int numChannels, int maxBlockSize) override;
        void  resetDsp() override;
        float processDsp(const Block& block, float* gains) override;

    private:
        void updateSettings();

        std::atomic<float> &threshold, &ratio, &knee, &attack, &release, &outputGain, &autoMakeup, &mode;
        std::atomic<float> &sidechain, &hpfHz, &hpfSlope, &lpfHz, &lpfSlope;

        zc::dsp::Compressor compressor;
        zc::dsp::DetectorFilter detectorFilter;
        // サイドチェインのバスは 5 スロットで共有するので、フィルタは写しに掛ける
        juce::AudioBuffer<float> detection;
    };
} // namespace zs
