// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <array>

namespace zg::dsp {

// ゼロレイテンシー・フィードフォワード・ゲート / エキスパンダー / ダッカー
//  - JUCE に依存しない。プラグインと Web デモ（wasm/）が、この同じコードを使う。
//  - 検出信号から、サンプルごとの共通ゲインを作るだけ。音に掛けるのは呼び出し側（L/R で像がずれない）。
//
//  ON / OFF の状態（ヒステリシスとホールド）:
//    検出レベルが Threshold に届いたら ON。Threshold - Hysteresis を下回ったまま Hold が過ぎたら OFF。
//  静的カーブ（d = Threshold から「下げる側」へ離れた量、dB）:
//    0 <= d <= Knee : (Ratio - 1) * d^2 / (2 * Knee)
//    d >  Knee      : (Ratio - 1) * (d - Knee / 2)
//    どちらも Range で頭打ち。ニーは下げる側にだけ置く（中央に置くと、高い Ratio では Threshold ちょうどの音まで
//    大きく下がってしまう）。
//  モード:
//    Gate: 下げる側 = Threshold より下。ON の間は何もしない（GR = 0）。Ratio が低ければエキスパンダー、高ければゲート。
//    Duck: 下げる側 = Threshold より上（Gate の左右反転）。ON の間は、それまでの最大の検出レベルで決まる量を保つ。
//  時定数（どちらも 63 % 進むまでの時間）:
//    音量が下がる向きは dB で、上がる向きはリニアのゲインで平滑化する。上がる向きも dB にすると、Range が深いほど
//    立ち上がりが遅れて頭が欠けるため。Gate では Attack = 上がる向き、Duck では Attack = 下がる向き。
class Gate
{
public:
    enum class Mode
    {
        Gate = 0,
        Duck,
    };

    // Threshold がこの値（下端）なら OFF。何も下げない。
    static constexpr float kThresholdOffDb = -80.0f;
    // 検出レベルを、直近この長さの最大ピークで測る。波形は半周期ごとに 0 を通るので、瞬時値だと低い音でカーブが
    //  ばたつく（10 ms なら 50 Hz 以上で一定になる）。上がる向きは待たないので、立ち上がりは遅れない。
    static constexpr double kPeakWindowSeconds = 0.01;

    void prepare(double sampleRate) noexcept;
    // 「ずっと無音だった」状態に戻す（Gate は閉じた状態、Duck は下げていない状態から始まる）
    void reset() noexcept;
    // 素通しだった音の続きとして始める。prepare / reset の後、最初の process の前に呼ぶ。
    //  検出の窓が埋まるまで何も下げずに待つ。その間に Threshold へ届けば開いたまま、届かなければ Release で閉じる。
    void continueFromDry() noexcept;

    void setMode(Mode newMode) noexcept;
    void setThresholdDb(float db) noexcept;   // -80..0（-80 = OFF）
    void setRatio(float newRatio) noexcept;   // 1..100
    void setRangeDb(float db) noexcept;       // -80..0（下げる量の上限）
    void setHysteresisDb(float db) noexcept;  // 0..24
    void setKneeDb(float db) noexcept;        // 0..24
    void setAttackMs(float ms) noexcept;      // 0.01..500
    void setHoldMs(float ms) noexcept;        // 1..2000
    void setReleaseMs(float ms) noexcept;     // 1..4000

    // 検出信号 → gainOut（リニア、0..1）。戻り値は区間の最小ゲイン（= 最大リダクション）。
    //  detectR は detectL と同じでもよい（モノ）。detectL が nullptr なら検出信号なしとみなし、何も下げない。
    float process(const float* detectL, const float* detectR, float* gainOut, int numSamples) noexcept;

    // 直近の検出レベル（dBFS、下限 -120）。カーブの上の動作点を描くのに使う。
    float getDetectorDb() const noexcept { return levelDb; }

private:
    static constexpr int kNumBuckets = 8;

    void updateThresholds() noexcept;
    void updateTimes() noexcept;
    void pushDetector(float absSample) noexcept;
    float reductionForDistance(float distanceDb) const noexcept;
    float updateTargetDb() noexcept;
    void moveTowards(double targetDb) noexcept;

    // パラメータ
    Mode  mode         = Mode::Gate;
    float thresholdDb  = kThresholdOffDb;
    float ratio        = 4.0f;
    float maxReduction = 40.0f; // = -Range
    float hysteresisDb = 6.0f;
    float kneeDb       = 6.0f;
    float attackMs     = 1.0f;
    float holdMs       = 50.0f;
    float releaseMs    = 100.0f;

    // パラメータから作る値
    double sampleRate  = 48000.0;
    float  onLevel     = 0.0f; // Threshold（リニア）
    float  offLevel    = 0.0f; // Threshold - Hysteresis（リニア）
    int    holdSamples = 0;
    double attackCoeff = 0.0, releaseCoeff = 0.0;

    // 検出器: 長さ bucketSize の区間の最大値を kNumBuckets 個と、いま集めている区間
    std::array<float, kNumBuckets> buckets {};
    int   bucketSize  = 1;
    int   bucketIndex = 0;
    int   bucketFill  = 0;
    float bucketPeak  = 0.0f;
    float level       = 0.0f;    // 窓の最大ピーク（リニア）
    float levelDb     = -120.0f;

    // ON / OFF
    bool  active          = false;
    int   quietSamples    = 0;       // 最後に offLevel へ届いてからのサンプル数
    float activePeakDb    = -120.0f; // ON になってからの最大の検出レベル（Duck）

    // 平滑化したリダクション。dB とリニアの両方を持つ（向きによって平滑化する領域が違う）。
    //  float だと、長い時定数では 1 サンプルぶんの動きが丸めで消え、目標の手前で止まってしまう。
    bool   started      = false;
    int    drySamples   = 0;         // 素通しで待つ残りのサンプル数（continueFromDry）
    double reductionDb  = 0.0;
    double gain         = 1.0;
    double lastTargetDb = 0.0, lastTargetGain = 1.0; // 目標のリニア値の使い回し
};

} // namespace zg::dsp
