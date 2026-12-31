// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "EffectUnit.h"

#include "ParameterBuilder.h"
#include "comp/CompUnit.h"
#include "eq/EqUnit.h"
#include "gate/GateUnit.h"
#include "limit/LimitUnit.h"

#include <algorithm>
#include <cmath>

namespace zs
{
    namespace
    {
        template <typename Combine>
        float update(std::atomic<float>& slot, Combine&& combine) noexcept
        {
            float previous = slot.load(std::memory_order_relaxed);
            while (! slot.compare_exchange_weak(previous, combine(previous), std::memory_order_acq_rel, std::memory_order_relaxed)) {}
            return previous;
        }

        void raise(std::atomic<float>& slot, float value) noexcept
        {
            update(slot, [value](float current) { return juce::jmax(current, value); });
        }

        // 60 Hz で約 20 dB/秒の戻り
        constexpr float kDecay = 0.965f;

        float readAndDecay(std::atomic<float>& slot) noexcept
        {
            return update(slot, [](float current) { return current * kDecay; });
        }
    } // namespace

    void EffectUnit::LevelTap::measure(const juce::AudioBuffer<float>& buffer, float* peakPerSample)
    {
        const int numSamples = buffer.getNumSamples();
        const auto* l = buffer.getReadPointer(0);
        const auto* r = buffer.getReadPointer(juce::jmin(1, buffer.getNumChannels() - 1));
        float maxL = 0.0f, maxR = 0.0f, squaresL = 0.0f, squaresR = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float absL = std::abs(l[i]);
            const float absR = std::abs(r[i]);
            maxL = juce::jmax(maxL, absL);
            maxR = juce::jmax(maxR, absR);
            squaresL += l[i] * l[i];
            squaresR += r[i] * r[i];
            if (peakPerSample != nullptr)
                peakPerSample[i] = juce::jmax(absL, absR);
        }
        const float perSample = 1.0f / static_cast<float>(numSamples);
        raise(peakL, maxL);
        raise(peakR, maxR);
        raise(rmsL, std::sqrt(squaresL * perSample));
        raise(rmsR, std::sqrt(squaresR * perSample));
        momentary.processBlock(buffer);
    }

    void EffectUnit::LevelTap::clear()
    {
        for (auto* value : { &peakL, &peakR, &rmsL, &rmsR })
            value->store(0.0f, std::memory_order_relaxed);
        momentary.reset();
    }

    EffectUnit::EffectUnit(State& newState, int unit)
        : state(newState), unitNumber(unit), bypass(parameter(juce::String("BYPASS")))
    {
    }

    EffectUnit::~EffectUnit() { meterTimer.stopTimer(); }

    std::atomic<float>& EffectUnit::parameter(const juce::String& id) const
    {
        auto* value = state.getRawParameterValue(unitIdPrefix(unitNumber) + id);
        jassert(value != nullptr);
        return *value;
    }

    float EffectUnit::clamped(const std::atomic<float>& value, float low, float high, float fallback) noexcept
    {
        const float v = value.load();
        return juce::jlimit(low, high, std::isfinite(v) ? v : fallback);
    }

    void EffectUnit::applyGain(juce::AudioBuffer<float>& buffer, float gain) noexcept
    {
        if (std::abs(gain - 1.0f) > 1.0e-6f)
            buffer.applyGain(gain);
    }

    void EffectUnit::removeNonFinite(juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
                if (! std::isfinite(data[i]))
                    data[i] = 0.0f;
        }
    }

    int EffectUnit::sidechainSlope(const std::atomic<float>& value) noexcept
    {
        static constexpr int kSlopes[] = { 6, 12, 18, 24 };
        return kSlopes[juce::jlimit(0, 3, indexOf(value))];
    }

    void EffectUnit::prepare(double sampleRate, int numChannels, int maxBlockSize)
    {
        prepareDsp(sampleRate, numChannels, maxBlockSize);
        bypassSwitch.prepare(sampleRate, numChannels, maxBlockSize, isOn(bypass));
        input.momentary.prepareToPlay(sampleRate, maxBlockSize);
        output.momentary.prepareToPlay(sampleRate, maxBlockSize);
        waveform.prepare(sampleRate);
        gainScratch.assign(static_cast<size_t>(maxBlockSize), 1.0f);
        inputPeakScratch.assign(static_cast<size_t>(maxBlockSize), 0.0f);
    }

    void EffectUnit::release()
    {
        resetDsp();
        input.momentary.reset();
        output.momentary.reset();
    }

    void EffectUnit::insertIntoRunningAudio()
    {
        insertDsp();
        input.clear();
        output.clear();
        waveform.restartSlice();
    }

    void EffectUnit::process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& sidechain, bool offline)
    {
        const int numSamples = buffer.getNumSamples();
        // 約束より長いブロックを渡すホストへの保険（普通は prepare の確保で足りる）
        if (static_cast<int>(gainScratch.size()) < numSamples)
        {
            gainScratch.resize(static_cast<size_t>(numSamples), 1.0f);
            inputPeakScratch.resize(static_cast<size_t>(numSamples), 0.0f);
        }

        removeNonFinite(buffer, buffer.getNumChannels(), numSamples);
        const bool bypassed = isOn(bypass);
        bypassSwitch.captureInput(buffer, buffer.getNumChannels(), bypassed);

        const bool viewed = viewers.load(std::memory_order_acquire) != 0;
        if (viewed && ! wasViewed)
        {
            // 見ていなかった間の古い値から始めない
            input.clear();
            output.clear();
            waveform.restartSlice();
        }
        wasViewed = viewed;

        const Block block { buffer, sidechain, offline, viewed };
        if (viewed)
        {
            input.measure(buffer, inputPeakScratch.data());
            tapInput(block);
        }

        float minGain = processDsp(block, gainScratch.data());
        if (viewed)
        {
            // バイパス中に出る音には、リダクションが掛かっていない
            if (bypassed)
            {
                minGain = 1.0f;
                std::fill_n(gainScratch.data(), numSamples, 1.0f);
            }
            lastMinGain.store(minGain, std::memory_order_release);
            update(minGainAccum, [minGain](float current) { return juce::jmin(current, minGain); });
            blockProcessed.store(true, std::memory_order_release);
            if (hasWaveform())
                waveform.push(inputPeakScratch.data(), gainScratch.data(), numSamples);
        }

        bypassSwitch.apply(buffer);
        if (viewed)
        {
            output.measure(buffer, nullptr);
            tapOutput(block);
        }
    }

    void EffectUnit::setViewed(Viewer viewer, bool isViewed)
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        const int bit = 1 << static_cast<int>(viewer);
        const int before = viewers.load(std::memory_order_relaxed);
        const int after = isViewed ? (before | bit) : (before & ~bit);
        if (after == before)
            return;

        if (hasWaveform())
            waveform.setEnabled(static_cast<int>(viewer), isViewed);
        if (before == 0)
        {
            meters = {};
            minGainAccum.store(1.0f, std::memory_order_relaxed);
            detectorDb.store(kMinDetectorDb, std::memory_order_relaxed);
            ticksWithoutAudio = 0;
        }
        viewers.store(after, std::memory_order_release);
        if (after != 0 && ! meterTimer.isTimerRunning())
            meterTimer.startTimerHz(60);
        else if (after == 0)
            meterTimer.stopTimer();
    }

    EffectUnit::Meters EffectUnit::getMeters() const noexcept
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        return meters;
    }

    float EffectUnit::gainToReductionDb(float gain) const noexcept
    {
        return gain >= 1.0f ? 0.0f : -juce::Decibels::gainToDecibels(gain, meterFloorDb());
    }

    // 区間の最大を読むと戻りが進むので、読み手（画面とスマホ）が増えても速さが変わらないよう、ここだけが読む
    void EffectUnit::updateMeters()
    {
        // ホストが処理を止めたら（0.5 秒）、GR と検出レベルも下限へ戻す
        constexpr int   kIdleTicks = 30;
        constexpr float kDetectorFallDb = 0.31f; // kDecay と同じ速さ

        meters.inPeakL  = readAndDecay(input.peakL);
        meters.inPeakR  = readAndDecay(input.peakR);
        meters.outPeakL = readAndDecay(output.peakL);
        meters.outPeakR = readAndDecay(output.peakR);
        meters.inRmsL   = readAndDecay(input.rmsL);
        meters.inRmsR   = readAndDecay(input.rmsR);
        meters.outRmsL  = readAndDecay(output.rmsL);
        meters.outRmsR  = readAndDecay(output.rmsR);
        meters.inMomentary  = input.momentary.getMomentaryLKFS();
        meters.outMomentary = output.momentary.getMomentaryLKFS();

        const bool running = blockProcessed.exchange(false, std::memory_order_acq_rel);
        ticksWithoutAudio = running ? 0 : ticksWithoutAudio + 1;
        if (! showsLastReduction())
        {
            meters.minGain = update(minGainAccum, [](float current) { return 1.0f - (1.0f - current) * kDecay; });
        }
        else if (running)
        {
            meters.minGain = lastMinGain.load(std::memory_order_acquire);
        }
        else if (ticksWithoutAudio > kIdleTicks)
        {
            meters.minGain = 1.0f - (1.0f - meters.minGain) * kDecay;
            detectorDb.store(juce::jmax(kMinDetectorDb, detectorDb.load(std::memory_order_relaxed) - kDetectorFallDb),
                             std::memory_order_release);
        }
        meters.detectorDb = detectorDb.load(std::memory_order_acquire);
        updateViewedData();
    }

    std::vector<std::unique_ptr<EffectUnit>> createUnits(juce::AudioProcessorValueTreeState& state)
    {
        std::vector<std::unique_ptr<EffectUnit>> units;
        for (int unit = 0; unit < kNumUnits; ++unit)
        {
            switch (unitType(unit))
            {
                case EffectType::gate:  units.push_back(std::make_unique<GateUnit>(state, unit)); break;
                case EffectType::comp:  units.push_back(std::make_unique<CompUnit>(state, unit)); break;
                case EffectType::eq:    units.push_back(std::make_unique<EqUnit>(state, unit)); break;
                case EffectType::limit: units.push_back(std::make_unique<LimitUnit>(state, unit)); break;
            }
        }
        return units;
    }

    std::unique_ptr<juce::AudioProcessorParameterGroup> createUnitParameters(int unit)
    {
        ParameterBuilder builder(unit);
        switch (unitType(unit))
        {
            case EffectType::gate:  GateUnit::addParameters(builder); break;
            case EffectType::comp:  CompUnit::addParameters(builder); break;
            case EffectType::eq:    EqUnit::addParameters(builder); break;
            case EffectType::limit: LimitUnit::addParameters(builder); break;
        }
        return builder.takeGroup();
    }
} // namespace zs
