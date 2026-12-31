// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <vector>

#include "EffectTypes.h"
#include "WaveformTap.h"
#include "gate/dsp/MomentaryProcessor.h"
#include "../util/BypassSwitch.h"

namespace zs
{
    // エフェクト 1 台。元の製品の processBlock と同じ順に処理する:
    //  入力の NaN / Inf を除く → 入力のメーター → 本体と出力ゲイン（processDsp）→ バイパスの切り替え → 出力のメーター
    //
    //  メーター・波形・スペクトラムは、画面かスマホが見ている間だけ計算する（setViewed）。
    //  1 台だけの製品と違い、見えていない分まで 5 台とも測ると、そちらの方が重くなるため。
    class EffectUnit
    {
    public:
        using State = juce::AudioProcessorValueTreeState;

        enum class Viewer { editor = 0, remote };
        static_assert(WaveformTap::kNumReaders == 2, "one reader per Viewer");

        static constexpr float kMinLkfs       = -70.0f;
        static constexpr float kMinDetectorDb = -120.0f;

        // メーターの値。音量はリニア
        struct Meters
        {
            float inPeakL = 0.0f, inPeakR = 0.0f, outPeakL = 0.0f, outPeakR = 0.0f;
            float inRmsL = 0.0f, inRmsR = 0.0f, outRmsL = 0.0f, outRmsR = 0.0f;
            float inMomentary = kMinLkfs, outMomentary = kMinLkfs; // LKFS
            float minGain = 1.0f;
            float detectorDb = kMinDetectorDb; // Gate の検出レベル（カーブの上の点）
        };

        EffectUnit(State& state, int unit);
        virtual ~EffectUnit();

        int index() const noexcept { return unitNumber; }
        EffectType type() const noexcept { return unitType(unitNumber); }

        // ---- audio thread（prepare / release はホストが音を止めている間）----
        void prepare(double sampleRate, int numChannels, int maxBlockSize);
        void release();
        // 使っていなかったユニットを、鳴っている音の途中に差し込む直前に呼ぶ（前に使ったときの状態を消す）
        void insertIntoRunningAudio();
        void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& sidechain, bool offline);

        // ---- メッセージスレッド ----
        void setViewed(Viewer viewer, bool isViewed);
        Meters getMeters() const noexcept;
        // メーターの値を 1 コマ（1/60 秒）進める。見られている間はタイマーが呼ぶ（ほかに呼ぶのはテストだけ）
        void updateMeters();
        // NaN / Inf を 0 にする
        static void removeNonFinite(juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept;
        // リニアのゲイン → 0 以上の dB（表示の下限は製品ごと）
        float gainToReductionDb(float gain) const noexcept;
        // メーターの音量の下限（dB）。Gate だけ -80、ほかは -60
        virtual float meterFloorDb() const noexcept { return -60.0f; }

        WaveformTap waveform;
        virtual bool hasWaveform() const noexcept { return true; }

        // EQ のスペクトラム。新しいフレームができるたびに、それぞれの世代が進む
        struct Spectrum
        {
            const float* pre = nullptr;
            const float* post = nullptr;
            int numBins = 0;
            juce::uint32 preGeneration = 0, postGeneration = 0;
        };
        virtual Spectrum getSpectrum() const noexcept { return {}; }

    protected:
        struct Block
        {
            juce::AudioBuffer<float>& buffer;
            const juce::AudioBuffer<float>& sidechain; // バスが無ければ 0 チャンネル
            bool offline;
            bool viewed; // メーターなどを誰かが見ている
        };

        virtual void prepareDsp(double sampleRate, int numChannels, int maxBlockSize) = 0;
        virtual void resetDsp() = 0;
        virtual void insertDsp() { resetDsp(); }
        // 本体と出力ゲイン。gains にはサンプルごとのゲイン（リニア）を書く。戻り値はその最小値
        virtual float processDsp(const Block& block, float* gains) = 0;
        virtual void tapInput(const Block&) {}
        virtual void tapOutput(const Block&) {}
        virtual void updateViewedData() {} // メッセージスレッド、見られている間 60 Hz
        // true: GR のメーターは最後のブロックの値をそのまま出す（Gate）。false: 0 に向かって戻していく
        virtual bool showsLastReduction() const noexcept { return false; }

        std::atomic<float>& parameter(const juce::ParameterID& id) const { return parameter(id.getParamID()); }
        std::atomic<float>& parameter(const juce::String& id) const;

        void setDetectorDb(float db) noexcept { detectorDb.store(db, std::memory_order_release); }

        static bool  isOn(const std::atomic<float>& value) noexcept { return value.load() > 0.5f; }
        static int   indexOf(const std::atomic<float>& value) noexcept { return static_cast<int>(value.load() + 0.5f); }
        static float clamped(const std::atomic<float>& value, float low, float high, float fallback) noexcept;
        static void  applyGain(juce::AudioBuffer<float>& buffer, float gain) noexcept;
        // SC フィルタの選択肢 → dB/oct
        static int   sidechainSlope(const std::atomic<float>& value) noexcept;

    private:
        // 区間の最大（peak と RMS）。audio thread が上げ、60 Hz のタイマーだけが読んで下げる
        struct LevelTap
        {
            std::atomic<float> peakL { 0.0f }, peakR { 0.0f }, rmsL { 0.0f }, rmsR { 0.0f };
            zg::dsp::MomentaryProcessor momentary;

            void measure(const juce::AudioBuffer<float>& buffer, float* peakPerSample);
            void clear();
        };

        State& state;
        const int unitNumber;
        std::atomic<float>& bypass;

        audioutil::BypassSwitch bypassSwitch;
        std::vector<float> gainScratch, inputPeakScratch;

        LevelTap input, output;
        std::atomic<float> minGainAccum { 1.0f };       // showsLastReduction() == false
        std::atomic<float> lastMinGain { 1.0f };        // showsLastReduction() == true
        std::atomic<bool>  blockProcessed { false };
        std::atomic<float> detectorDb { kMinDetectorDb };

        std::atomic<int> viewers { 0 }; // Viewer ごとの bit
        bool wasViewed = false;         // audio thread
        int  ticksWithoutAudio = 0;     // ここから下はメッセージスレッド
        Meters meters;
        juce::TimedCallback meterTimer { [this] { updateMeters(); } };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EffectUnit)
    };

    // 全ユニットを作る。並びは unitIndex() の順
    std::vector<std::unique_ptr<EffectUnit>> createUnits(juce::AudioProcessorValueTreeState& state);
    // 全ユニットのパラメータ（APVTS を作るときに使う）
    std::unique_ptr<juce::AudioProcessorParameterGroup> createUnitParameters(int unit);
} // namespace zs
