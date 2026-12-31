// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <array>

namespace zg::dsp {

// 検出経路用の HPF + LPF。
//  - JUCE に依存しない。プラグインと Web デモ（wasm/）が、この同じコードを使う。
//  - 出力の音には掛からず、開閉の判定に使う信号だけを帯域制限する（SC Listen で試聴するときを除く）。
//  - スロープは 6/12/18/24 dB/oct（Butterworth カスケード、最小位相、ゼロレイテンシー）。
//  - HPF は freqHz <= kOffHpfHz で OFF、LPF は freqHz >= kOffLpfHz で OFF（端 = バイパス）。
//  - 係数の計算もメモリを確保しないので、audio thread からそのまま呼べる。
class DetectorFilter
{
public:
    static constexpr int   kMaxChannels = 2;
    static constexpr float kOffHpfHz    = 10.0f;
    static constexpr float kOffLpfHz    = 24000.0f;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    // freqHz が OFF 域なら無効。slopeDbPerOct は 6/12/18/24。
    void setHighPass(float freqHz, int slopeDbPerOct) noexcept;
    void setLowPass (float freqHz, int slopeDbPerOct) noexcept;

    // in-place 処理。両方 OFF なら何もしない。
    void process(float* const* channels, int numChannels, int numSamples) noexcept;

private:
    // 24 dB/oct = 2 次 2 段、18 dB/oct = 2 次 1 段 + 1 次 1 段。どれも最大 2 段。
    static constexpr int kMaxStages = 2;

    struct Stage
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        std::array<double, kMaxChannels> z1 {}, z2 {};
    };

    struct Filter
    {
        float freqHz = 0.0f;
        int   slope = 12;
        int   numStages = 0;
        std::array<Stage, kMaxStages> stages {};
    };

    // 値が変わったときだけ true
    static bool update(Filter& filter, float freqHz, int slopeDbPerOct) noexcept;
    void rebuild(Filter& filter, bool isHighPass) const noexcept;
    static void run(Filter& filter, float* const* channels, int numChannels, int numSamples) noexcept;

    double sampleRate = 48000.0;
    Filter highPass { kOffHpfHz };
    Filter lowPass  { kOffLpfHz };
};

} // namespace zg::dsp
