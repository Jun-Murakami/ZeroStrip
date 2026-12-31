// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "DetectorFilter.h"

#include <algorithm>
#include <cmath>

namespace zg::dsp {

namespace {

constexpr double kPi = 3.14159265358979323846;

// Butterworth n 次を 2 次の段に分解した各段の Q と、1 次の段の有無。
struct SlopePlan { int numBiquads; bool firstOrder; double q[2]; };

SlopePlan slopePlan(int slopeDbPerOct) noexcept
{
    switch (slopeDbPerOct)
    {
        case 6:  return { 0, true,  { 0.0,        0.0        } };
        case 18: return { 1, true,  { 1.0,        0.0        } };
        case 24: return { 2, false, { 1.30656296, 0.54119610 } };
        default: return { 1, false, { 0.70710678, 0.0        } };
    }
}

} // namespace

void DetectorFilter::prepare(double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    rebuild(highPass, true);
    rebuild(lowPass, false);
    reset();
}

void DetectorFilter::reset() noexcept
{
    for (auto* filter : { &highPass, &lowPass })
        for (auto& stage : filter->stages)
        {
            stage.z1.fill(0.0);
            stage.z2.fill(0.0);
        }
}

bool DetectorFilter::update(Filter& filter, float freqHz, int slopeDbPerOct) noexcept
{
    const bool changed = freqHz < filter.freqHz || freqHz > filter.freqHz || slopeDbPerOct != filter.slope;
    filter.freqHz = freqHz;
    filter.slope  = slopeDbPerOct;
    return changed;
}

void DetectorFilter::setHighPass(float freqHz, int slopeDbPerOct) noexcept
{
    if (update(highPass, freqHz, slopeDbPerOct))
        rebuild(highPass, true);
}

void DetectorFilter::setLowPass(float freqHz, int slopeDbPerOct) noexcept
{
    if (update(lowPass, freqHz, slopeDbPerOct))
        rebuild(lowPass, false);
}

void DetectorFilter::rebuild(Filter& filter, bool isHighPass) const noexcept
{
    const bool enabled = std::isfinite(filter.freqHz)
                         && (isHighPass ? filter.freqHz > kOffHpfHz : filter.freqHz < kOffLpfHz);
    const int stagesBefore = filter.numStages;
    filter.numStages = 0;
    if (! enabled)
        return;

    const auto plan = slopePlan(filter.slope);
    const double f = std::clamp(static_cast<double>(filter.freqHz), 10.0, sampleRate * 0.49);
    const double w = std::tan(kPi * f / sampleRate);
    for (int i = 0; i < plan.numBiquads; ++i)
    {
        auto& s = filter.stages[static_cast<size_t>(filter.numStages++)];
        const double norm = 1.0 / (1.0 + w / plan.q[i] + w * w);
        s.b0 = isHighPass ? norm : w * w * norm;
        s.b1 = isHighPass ? -2.0 * s.b0 : 2.0 * s.b0;
        s.b2 = s.b0;
        s.a1 = 2.0 * (w * w - 1.0) * norm;
        s.a2 = (1.0 - w / plan.q[i] + w * w) * norm;
    }
    if (plan.firstOrder)
    {
        auto& s = filter.stages[static_cast<size_t>(filter.numStages++)];
        const double norm = 1.0 / (1.0 + w);
        s.b0 = isHighPass ? norm : w * norm;
        s.b1 = isHighPass ? -s.b0 : s.b0;
        s.b2 = 0.0;
        s.a1 = (w - 1.0) * norm;
        s.a2 = 0.0;
    }
    // 使っていなかった段に、以前の音の残りがあるとプチッと鳴る
    for (int i = stagesBefore; i < filter.numStages; ++i)
    {
        filter.stages[static_cast<size_t>(i)].z1.fill(0.0);
        filter.stages[static_cast<size_t>(i)].z2.fill(0.0);
    }
}

void DetectorFilter::run(Filter& filter, float* const* channels, int numChannels, int numSamples) noexcept
{
    for (int i = 0; i < filter.numStages; ++i)
    {
        auto& s = filter.stages[static_cast<size_t>(i)];
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = channels[ch];
            double z1 = s.z1[static_cast<size_t>(ch)], z2 = s.z2[static_cast<size_t>(ch)];
            for (int n = 0; n < numSamples; ++n)
            {
                const double x = data[n];
                const double y = s.b0 * x + z1;
                z1 = s.b1 * x - s.a1 * y + z2;
                z2 = s.b2 * x - s.a2 * y;
                data[n] = static_cast<float>(y);
            }
            // 無音が続くと非正規化数まで落ちて重くなる（WASM には FTZ が無い）
            s.z1[static_cast<size_t>(ch)] = std::fabs(z1) < 1.0e-20 ? 0.0 : z1;
            s.z2[static_cast<size_t>(ch)] = std::fabs(z2) < 1.0e-20 ? 0.0 : z2;
        }
    }
}

void DetectorFilter::process(float* const* channels, int numChannels, int numSamples) noexcept
{
    numChannels = std::min(numChannels, kMaxChannels);
    run(highPass, channels, numChannels, numSamples);
    run(lowPass, channels, numChannels, numSamples);
}

} // namespace zg::dsp
