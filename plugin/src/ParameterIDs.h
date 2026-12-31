// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "effects/EffectTypes.h"

namespace zs::id
{
    // ZeroStrip 全体のパラメータ
    // - BYPASS:       DAW のバイパスとスマホのバイパスボタン（全製品共通の ID）。スロットと出力段の全部を飛ばす
    // - OUTPUT_GAIN:  -24..+24 dB（既定 0）。5 スロットの後の音量
    // - VU_REFERENCE: 0 VU にする音量。-24..0 dBFS、1 dB 刻み（既定 -18）。表示だけ
    // - ACTIVE_SLOT:  画面で開いているスロット。表示だけなので、オートメーションの一覧には出さない
    // - SLOT_1..5:    そのスロットに差し込むエフェクト。0 = Empty、1.. = Gate 1..5, Comp 1..5, EQ 1..5, Limit 1..5
    //
    // エフェクトのパラメータは、スロットではなくエフェクトの側に付く（GATE1_THRESHOLD、EQ2_BAND0_FREQ など）。
    //  スロットに付けると、並べ替えたときに、描いたオートメーションが別のエフェクトを動かしてしまう。
    //  ID の後半（THRESHOLD など）は、元の製品と同じ（effects/<エフェクト>/ParameterIDs.h）。
    const juce::ParameterID BYPASS       { "BYPASS",       1 };
    const juce::ParameterID OUTPUT_GAIN  { "OUTPUT_GAIN",  1 };
    const juce::ParameterID VU_REFERENCE { "VU_REFERENCE", 1 };
    const juce::ParameterID ACTIVE_SLOT  { "ACTIVE_SLOT",  1 };

    inline juce::ParameterID slot(int index) { return { "SLOT_" + juce::String(index + 1), 1 }; }
} // namespace zs::id
