// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include "ParameterIDs.h"
#include "StripChain.h"
#include "effects/EffectUnit.h"
#include "effects/eq/dsp/Analyzer.h"
#include "source_player.h"
#include "util/BypassSwitch.h"
#include "vu/VuMeter.h"

#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace zs_wasm
{
    // Web デモの音声処理。スロットの切り替え・4 つのエフェクト・VU は、プラグインと同じソース（plugin/src）を使う。
    //  ここにあるのは PluginProcessor（processBlock）と PluginEditor（メーターを画面へ送る形）に当たる部分だけなので、
    //  その 2 つを変えたら、こちらも合わせる。
    class StripEngine
    {
    public:
        // readMeters() が書く値の並び。public-web/worklet/dsp-processor.js と揃える
        enum MeterIndex
        {
            kUnit = 0, kMode,
            kInPeakL, kInPeakR, kOutPeakL, kOutPeakR,
            kInRmsL, kInRmsR, kOutRmsL, kOutRmsR,
            kInMomentary, kOutMomentary,
            kReductionDb, kDetectorDb,
            kVuL, kVuR,
            kNumMeterValues
        };

        StripEngine(double newSampleRate, int maxBlockSize)
            : units((addParameters(state), zs::createUnits(state))),
              chain(units),
              bypass(*state.getRawParameterValue(zs::id::BYPASS.getParamID())),
              outputGain(*state.getRawParameterValue(zs::id::OUTPUT_GAIN.getParamID())),
              activeSlot(*state.getRawParameterValue(zs::id::ACTIVE_SLOT.getParamID())),
              sampleRate(std::isfinite(newSampleRate) && newSampleRate > 0.0 ? newSampleRate : 48000.0),
              blockSize(juce::jmax(1, maxBlockSize))
        {
            for (int i = 0; i < zs::kNumSlots; ++i)
                slots[static_cast<size_t>(i)] = state.getRawParameterValue(zs::id::slot(i).getParamID());
            player.prepare(sampleRate);
            prepare();
        }

        SourcePlayer player;

        int numParameters() const noexcept { return state.size(); }
        const char* parameterId(int index) const { return state.at(index).paramID.toRawUTF8(); }
        void setParameter(int index, float value) noexcept
        {
            if (index >= 0 && index < state.size())
                state.at(index).setRawValue(value);
        }

        // いまのパラメータで始め直す（再生前に画面で決めた設定へ、フェードで移らないようにする）
        void prepare()
        {
            chain.prepare(sampleRate, kNumChannels, blockSize, layout());
            sidechain.setSize(kNumChannels, blockSize);
            outputGainLinear.reset(sampleRate, 0.02);
            outputGainLinear.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(outputGain.load()));
            bypassSwitch.prepare(sampleRate, kNumChannels, blockSize, bypass.load() > 0.5f);
            for (auto& vu : vuMeters)
                vu.prepare(sampleRate, 0.005);
        }

        void process(float* left, float* right, int numSamples)
        {
            for (int start = 0; start < numSamples; start += blockSize)
                processBlock(left + start, right + start, juce::jmin(blockSize, numSamples - start));
        }

        // 1/60 秒ごとに呼ぶ（メーターの戻りの速さが、呼ぶ間隔で決まるため）
        void readMeters(float* out)
        {
            updateViewedUnit();
            std::fill_n(out, static_cast<int>(kNumMeterValues), 0.0f);
            out[kVuL]  = vuMeters[0].getLatestDbFS();
            out[kVuR]  = vuMeters[1].getLatestDbFS();
            out[kUnit] = static_cast<float>(viewedUnit);
            if (viewedUnit == zs::kNoUnit)
                return;

            auto& unit = *units[static_cast<size_t>(viewedUnit)];
            unit.updateMeters();
            const auto values = unit.getMeters();
            const auto toDb = [floor = unit.meterFloorDb()](float gain) { return juce::Decibels::gainToDecibels(gain, floor); };
            if (unit.type() != zs::EffectType::eq) // EQ は、どの測り方の値もまとめて送る
                out[kMode] = state.getRawParameterValue(zs::unitIdPrefix(viewedUnit) + "METERING_MODE")->load();
            out[kInPeakL]  = toDb(values.inPeakL);
            out[kInPeakR]  = toDb(values.inPeakR);
            out[kOutPeakL] = toDb(values.outPeakL);
            out[kOutPeakR] = toDb(values.outPeakR);
            out[kInRmsL]   = toDb(values.inRmsL);
            out[kInRmsR]   = toDb(values.inRmsR);
            out[kOutRmsL]  = toDb(values.outRmsL);
            out[kOutRmsR]  = toDb(values.outRmsR);
            out[kInMomentary]  = values.inMomentary;
            out[kOutMomentary] = values.outMomentary;
            out[kReductionDb]  = unit.gainToReductionDb(values.minGain);
            out[kDetectorDb]   = values.detectorDb;
        }

        // 新しい波形を最大 maxSlices 個読む。読んだ個数を返す
        int readWaveform(float* peaks, float* reductionsDb, int maxSlices)
        {
            if (viewedUnit == zs::kNoUnit)
                return 0;
            auto& unit = *units[static_cast<size_t>(viewedUnit)];
            if (! unit.hasWaveform())
                return 0;
            const int count = unit.waveform.read(kReader, peaks, reductionsDb, maxSlices, false);
            for (int i = 0; i < count; ++i)
                reductionsDb[i] = unit.gainToReductionDb(reductionsDb[i]);
            return count;
        }
        float waveformSliceHz() const noexcept { return units.front()->waveform.getSliceHz(); }

        // 新しいスペクトラムだけを書く。戻り値の bit 0 = pre、bit 1 = post
        static constexpr int kNumSpectrumBins = ze::dsp::Analyzer::kNumDisplayBins;
        int readSpectrum(float* pre, float* post)
        {
            if (viewedUnit == zs::kNoUnit)
                return 0;
            const auto spectrum = units[static_cast<size_t>(viewedUnit)]->getSpectrum();
            int written = 0;
            if (spectrum.numBins == kNumSpectrumBins && spectrum.preGeneration != preGeneration)
            {
                std::copy_n(spectrum.pre, kNumSpectrumBins, pre);
                written |= 1;
            }
            if (spectrum.numBins == kNumSpectrumBins && spectrum.postGeneration != postGeneration)
            {
                std::copy_n(spectrum.post, kNumSpectrumBins, post);
                written |= 2;
            }
            preGeneration  = spectrum.preGeneration;
            postGeneration = spectrum.postGeneration;
            return written;
        }

    private:
        static constexpr int kNumChannels = 2;
        static constexpr int kReader = static_cast<int>(zs::EffectUnit::Viewer::editor);

        // 全体のパラメータ（PluginProcessor::createParameterLayout と同じ範囲・既定値）と、20 台分のパラメータ。
        //  VU_REFERENCE は表示だけなので、画面側にしか無い
        static void addParameters(juce::AudioProcessorValueTreeState& state)
        {
            using namespace zs;
            state.add(std::make_unique<juce::AudioParameterBool>(id::BYPASS, "Bypass", false));
            state.add(std::make_unique<juce::AudioParameterFloat>(
                id::OUTPUT_GAIN, "Output Gain", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f));
            state.add(std::make_unique<juce::RangedAudioParameter>(
                id::ACTIVE_SLOT, juce::NormalisableRange<float>(0.0f, static_cast<float>(kNumSlots - 1), 1.0f), 0.0f));
            for (int slot = 0; slot < kNumSlots; ++slot)
            {
                const int unit = slot < kNumEffectTypes ? unitIndex(static_cast<EffectType>(slot), 0) : kNoUnit;
                state.add(std::make_unique<juce::RangedAudioParameter>(
                    id::slot(slot), juce::NormalisableRange<float>(0.0f, static_cast<float>(kNumUnits), 1.0f),
                    static_cast<float>(slotValueFromUnit(unit))));
            }
            for (int unit = 0; unit < kNumUnits; ++unit)
                state.add(createUnitParameters(unit));
        }

        zs::SlotLayout layout() const noexcept
        {
            zs::SlotLayout result {};
            for (size_t i = 0; i < result.size(); ++i)
                result[i] = zs::unitFromSlotValue(static_cast<int>(slots[i]->load() + 0.5f));
            return zs::withoutDuplicates(result);
        }

        void processBlock(float* left, float* right, int numSamples)
        {
            player.render(left, right, numSamples);
            addInaudibleNoise(left, right, numSamples);
            float* const channels[] = { left, right };
            juce::AudioBuffer<float> buffer(channels, kNumChannels, numSamples);

            zs::EffectUnit::removeNonFinite(buffer, kNumChannels, numSamples);
            bypassSwitch.captureInput(buffer, kNumChannels, bypass.load() > 0.5f);

            // Web デモには外部の入力が無いので、再生している音そのものをサイドチェインとして渡す（姉妹製品のデモと同じ）
            for (int ch = 0; ch < kNumChannels; ++ch)
                sidechain.copyFrom(ch, 0, buffer, ch, 0, numSamples);
            const juce::AudioBuffer<float> key(sidechain.getArrayOfWritePointers(), kNumChannels, numSamples);
            chain.process(buffer, key, false, layout());

            outputGainLinear.setTargetValue(juce::Decibels::decibelsToGain(outputGain.load()));
            if (outputGainLinear.isSmoothing() || std::abs(outputGainLinear.getTargetValue() - 1.0f) > 1.0e-6f)
                outputGainLinear.applyGain(buffer, numSamples);
            bypassSwitch.apply(buffer);

            for (int ch = 0; ch < kNumChannels; ++ch)
                vuMeters[static_cast<size_t>(ch)].processBlock(buffer.getReadPointer(ch), numSamples);
        }

        // プラグインは ScopedNoDenormals で極小の値（denormal）を 0 にするが、WASM にはその仕組みが無い。
        //  無音が続くとフィルターの中身が denormal まで下がり、計算が何十倍も遅くなって音が途切れる。
        //  聞こえない大きさ（-300 dB）の雑音を足して、そこまで下がらないようにする（音のあるところでは丸めで消える）
        void addInaudibleNoise(float* left, float* right, int numSamples) noexcept
        {
            for (int i = 0; i < numSamples; ++i)
            {
                noiseState = noiseState * 1664525u + 1013904223u;
                const float noise = (noiseState & 0x80000000u) != 0 ? 1.0e-15f : -1.0e-15f;
                left[i]  += noise;
                right[i] += noise;
            }
        }

        // 画面で開いているスロットのユニットだけを測る（PluginEditor::updateViewedUnit と同じ）
        void updateViewedUnit()
        {
            const int slot = juce::jlimit(0, zs::kNumSlots - 1, static_cast<int>(activeSlot.load() + 0.5f));
            const int next = layout()[static_cast<size_t>(slot)];
            if (next == viewedUnit)
                return;
            if (viewedUnit != zs::kNoUnit)
                units[static_cast<size_t>(viewedUnit)]->setViewed(zs::EffectUnit::Viewer::editor, false);
            viewedUnit = next;
            if (viewedUnit == zs::kNoUnit)
                return;
            auto& unit = *units[static_cast<size_t>(viewedUnit)];
            unit.setViewed(zs::EffectUnit::Viewer::editor, true);
            const auto spectrum = unit.getSpectrum();
            preGeneration  = spectrum.preGeneration;
            postGeneration = spectrum.postGeneration;
        }

        juce::AudioProcessorValueTreeState state;
        std::vector<std::unique_ptr<zs::EffectUnit>> units;
        zs::StripChain chain;
        std::atomic<float> &bypass, &outputGain, &activeSlot;
        std::array<std::atomic<float>*, zs::kNumSlots> slots {};

        const double sampleRate;
        const int blockSize;
        juce::AudioBuffer<float> sidechain;
        juce::LinearSmoothedValue<float> outputGainLinear { 1.0f };
        audioutil::BypassSwitch bypassSwitch;
        std::array<tv::dsp::VuMeter, kNumChannels> vuMeters;

        juce::uint32 noiseState = 1;
        int viewedUnit = zs::kNoUnit;
        juce::uint32 preGeneration = 0, postGeneration = 0;
    };
} // namespace zs_wasm
