// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace zg::id {
    // ゼロレイテンシー・ゲート / エキスパンダー / ダッカー（動作の詳細は dsp/Gate.h）
    // - MODE:          0=Gate / 1=Duck（既定 Gate）。Duck は Threshold を超えたときに下げる（カーブが左右反転する）
    // - THRESHOLD:     -80..0 dBFS   (既定 -80 = OFF。何も下げない)
    // - RATIO:         1..100        (既定 4, log skew)。低ければエキスパンダー、高ければゲート。UI では 100 を ∞ と表示する
    // - RANGE_DB:      -80..0 dB     (既定 -40)。下げる量の上限
    // - HYSTERESIS_DB: 0..24 dB      (既定 6)。閉じる側のしきい値を、これだけ Threshold より下げる
    // - KNEE_DB:       0..24 dB      (既定 6)。Threshold から下げる側へ向かう幅
    // - ATTACK_MS:     0.01..500 ms  (既定 1, log skew)。Gate では開く速さ、Duck では下げる速さ
    // - HOLD_MS:       1..2000 ms    (既定 50, log skew)。閉じる側のしきい値を下回ってから、閉じ始めるまで
    // - RELEASE_MS:    1..4000 ms    (既定 100, log skew)。Gate では閉じる速さ、Duck では戻る速さ
    // - OUTPUT_GAIN:   -24..+24 dB   (既定 0)
    // - SIDECHAIN:     bool          (既定 OFF)。ON 時は外部サイドチェイン入力（バス 1）を検出ソースにする。
    //                                OFF 時は常にメイン信号を検出ソースにする。ホストのバス有効化挙動
    //                                （Bitwig + CLAP は未接続でもバスを active にする）に依存しないための明示トグル。
    // - SC_HPF_HZ:     10..24000 Hz  (既定 10 = OFF, log skew)。検出経路の HPF。LPF を超える値は UI 側で抑止
    // - SC_LPF_HZ:     10..24000 Hz  (既定 24000 = OFF, log skew)。検出経路の LPF。HPF 未満の値は UI 側で抑止
    // - SC_*_SLOPE:    6/12/18/24 dB/oct（既定 12）。Butterworth の次数
    //                                検出フィルタは SIDECHAIN ON のときだけ効く（OFF の間は UI にも出ない）。
    // - SC_LISTEN:     bool          (既定 OFF)。フィルタを通した検出信号を、処理した音の代わりに出す。
    //                                SIDECHAIN ON のときだけ効く（保存しない）
    // - METERING_MODE: 0=Peak / 1=RMS / 2=Momentary
    // - DISPLAY_MODE:  中央表示のモード（0=Metering / 1=Waveform、既定 Waveform）
    //
    // 2 番目の値は AU での並びを決める版。発売後に足すパラメータは大きくする（既存の並びを変えないため）
    const juce::ParameterID MODE          {"MODE",          1};
    const juce::ParameterID THRESHOLD     {"THRESHOLD",     1};
    const juce::ParameterID RATIO         {"RATIO",         1};
    const juce::ParameterID RANGE_DB      {"RANGE_DB",      1};
    const juce::ParameterID HYSTERESIS_DB {"HYSTERESIS_DB", 1};
    const juce::ParameterID KNEE_DB       {"KNEE_DB",       1};
    const juce::ParameterID ATTACK_MS     {"ATTACK_MS",     1};
    const juce::ParameterID HOLD_MS       {"HOLD_MS",       1};
    const juce::ParameterID RELEASE_MS    {"RELEASE_MS",    1};
    const juce::ParameterID OUTPUT_GAIN   {"OUTPUT_GAIN",   1};
    const juce::ParameterID SIDECHAIN     {"SIDECHAIN",     1};
    const juce::ParameterID SC_HPF_HZ     {"SC_HPF_HZ",     1};
    const juce::ParameterID SC_HPF_SLOPE  {"SC_HPF_SLOPE",  1};
    const juce::ParameterID SC_LPF_HZ     {"SC_LPF_HZ",     1};
    const juce::ParameterID SC_LPF_SLOPE  {"SC_LPF_SLOPE",  1};
    const juce::ParameterID SC_LISTEN     {"SC_LISTEN",     1};
    const juce::ParameterID METERING_MODE {"METERING_MODE", 1};
    const juce::ParameterID DISPLAY_MODE  {"DISPLAY_MODE",  1};
    // バイパス（全製品共通の ID。スマホのバイパスボタンもこの ID を探す）
    const juce::ParameterID BYPASS        {"BYPASS",        1};
}  // namespace zg::id
