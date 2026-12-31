// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include "../EffectUnit.h"
#include "dsp/DetectorFilter.h"
#include "dsp/Gate.h"

namespace zs
{
    class ParameterBuilder;

    // ZeroGate の processBlock と同じ処理（ゲート / エキスパンダー / ダッカー）
    class GateUnit final : public EffectUnit
    {
    public:
        GateUnit(State& state, int unit);
        static void addParameters(ParameterBuilder& builder);

        // リダクションの表示の上限が RANGE_DB の下端と同じ 80 dB
        float meterFloorDb() const noexcept override { return -80.0f; }

    protected:
        void  prepareDsp(double sampleRate, int numChannels, int maxBlockSize) override;
        void  resetDsp() override;
        void  insertDsp() override;
        float processDsp(const Block& block, float* gains) override;
        // 減衰させると、短く開いたゲートが閉じたままに見える
        bool  showsLastReduction() const noexcept override { return true; }

    private:
        void updateSettings();
        bool isListening() const noexcept { return isOn(sidechain) && isOn(listen); }
        // 検出信号を detection へ写す。チャンネル数を返す（0 = 信号なし）。フィルタはサイドチェインだけに掛ける
        int  fillDetection(const Block& block, bool useSidechain);
        // SC Listen: 処理した音を検出信号に差し替える（切り替えは 10 ms のクロスフェード）
        void mixInDetection(juce::AudioBuffer<float>& buffer, int numDetectionChannels) noexcept;

        std::atomic<float> &mode, &threshold, &ratio, &range, &hysteresis, &knee, &attack, &hold, &release;
        std::atomic<float> &outputGain, &sidechain, &hpfHz, &hpfSlope, &lpfHz, &lpfSlope, &listen;

        zg::dsp::Gate gate;
        zg::dsp::DetectorFilter detectorFilter;
        juce::LinearSmoothedValue<float> listenShare { 0.0f }; // 0 = 処理した音、1 = 検出信号
        juce::AudioBuffer<float> detection;
        bool starting  = true;  // 用意してから、まだ 1 度も音が来ていない
        bool hasPlayed = false; // このユニットで音を処理したことがある
    };
} // namespace zs
