// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "LimitUnit.h"

#include "../ParameterBuilder.h"
#include "ParameterIDs.h"

#include <cmath>

namespace zs
{
    namespace id = zl::id;

    LimitUnit::LimitUnit(State& state, int unit)
        : EffectUnit(state, unit),
          threshold(parameter(id::THRESHOLD)), outputGain(parameter(id::OUTPUT_GAIN)), release(parameter(id::RELEASE_MS)),
          autoRelease(parameter(id::AUTO_RELEASE)), mode(parameter(id::MODE)), bandCount(parameter(id::BAND_COUNT))
    {
    }

    void LimitUnit::addParameters(ParameterBuilder& p)
    {
        p.addFloat (id::THRESHOLD,     "Threshold",     p.linear(-30.0f, 0.0f), 0.0f, "dB");
        p.addFloat (id::OUTPUT_GAIN,   "Output Gain",   p.linear(-30.0f, 0.0f), 0.0f, "dB");
        p.addChoice(id::METERING_MODE, "Metering Mode", { "Peak", "RMS", "Momentary" }, 0);
        p.addFloat (id::RELEASE_MS,    "Release",       p.logarithmic(0.01f, 1000.0f), 1.0f, "ms");
        p.addBool  (id::AUTO_RELEASE,  "Auto Release",  true);
        p.addBool  (id::LINK,          "Link",          false);
        p.addChoice(id::MODE,          "Mode",          { "Single", "Multi" }, 1);
        p.addChoice(id::DISPLAY_MODE,  "Display Mode",  { "Metering", "Waveform" }, 0);
        p.addChoice(id::BAND_COUNT,    "Band Count",    { "3 Band", "4 Band", "5 Band" }, 0);
        p.addBool  (id::BYPASS,        "Bypass",        false);
    }

    void LimitUnit::prepareDsp(double sampleRate, int numChannels, int maxBlockSize)
    {
        limiter.prepare(sampleRate, numChannels);
        multibandLimiter.prepare(sampleRate, numChannels, maxBlockSize);
        limiter.setThresholdDb(threshold.load());
        multibandLimiter.setThresholdDb(threshold.load());
        limiter.setReleaseMs(release.load());
        limiter.setAutoReleaseEnabled(isOn(autoRelease));
        safetyGains.assign(static_cast<size_t>(maxBlockSize), 1.0f);
    }

    void LimitUnit::resetDsp()
    {
        limiter.reset();
        multibandLimiter.reset();
    }

    float LimitUnit::processDsp(const Block& block, float* gains)
    {
        const float thresholdDb = threshold.load();
        const int numSamples = block.buffer.getNumSamples();
        float minGain = 1.0f;

        limiter.setThresholdDb(thresholdDb);
        if (isOn(mode))
        {
            // バンドを足したときの位相によるはみ出しだけを拾えばよいので、短い時定数で固定する
            limiter.setReleaseMs(5.0f);
            limiter.setSlowReleaseMs(50.0f);
            limiter.setAutoReleaseEnabled(true);

            using Mode = zl::dsp::MultibandLimiter::Mode;
            const int count = indexOf(bandCount);
            multibandLimiter.setMode(count == 0 ? Mode::Band3 : count == 2 ? Mode::Band5 : Mode::Band4);
            multibandLimiter.setThresholdDb(thresholdDb);

            if (static_cast<int>(safetyGains.size()) < numSamples)
                safetyGains.resize(static_cast<size_t>(numSamples), 1.0f);
            const float bandGain   = multibandLimiter.processBlock(block.buffer, gains);
            const float safetyGain = limiter.processBlock(block.buffer, safetyGains.data());
            minGain = bandGain * safetyGain;
            juce::FloatVectorOperations::multiply(gains, safetyGains.data(), numSamples);
        }
        else
        {
            limiter.setReleaseMs(release.load());
            limiter.setSlowReleaseMs(150.0f);
            limiter.setAutoReleaseEnabled(isOn(autoRelease));
            minGain = limiter.processBlock(block.buffer, gains);
        }

        // Threshold を下げた分は自動で持ち上げる（出るピークは Threshold によらず Output Gain になる）
        applyGain(block.buffer, std::pow(10.0f, (outputGain.load() - thresholdDb) / 20.0f));
        return minGain;
    }
} // namespace zs
