// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include "../EffectUnit.h"
#include "dsp/Limiter.h"
#include "dsp/MultibandLimiter.h"

#include <vector>

namespace zs
{
    class ParameterBuilder;

    // ZeroLimit の processBlock と同じ処理
    class LimitUnit final : public EffectUnit
    {
    public:
        LimitUnit(State& state, int unit);
        static void addParameters(ParameterBuilder& builder);

    protected:
        void  prepareDsp(double sampleRate, int numChannels, int maxBlockSize) override;
        void  resetDsp() override;
        float processDsp(const Block& block, float* gains) override;

    private:
        std::atomic<float> &threshold, &outputGain, &release, &autoRelease, &mode, &bandCount;

        zl::dsp::ZeroLatencyLimiter limiter; // Multi では、バンドを足した後の最後の安全用
        zl::dsp::MultibandLimiter multibandLimiter;
        std::vector<float> safetyGains;
    };
} // namespace zs
