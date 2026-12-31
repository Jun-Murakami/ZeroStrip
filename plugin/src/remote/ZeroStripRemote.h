// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

// スマホリモート（JmRemote）の製品結線層。ZEROSTRIP_ENABLE_REMOTE のときだけビルドする。
//  接続・自動 ON・状態保存・トラック名・メーター送信の仕組みは JmRemote の JuceRemoteSession が持ち、
//  ここは「ZeroStrip がスマホに何を見せるか」だけを決める（JmRemote docs/04 の 3 層構造）。

#include <JuceRemoteSession.h>

class ZeroStripAudioProcessor;

namespace zs::remote
{
    // 1 フレームで送る波形 slice の最大数。スマホは 30 Hz で受け、slice は約 200 Hz なので 1 フレーム
    //  平均 7 個弱。タイマーの揺れで 2 フレーム分たまっても送り切れるよう余裕を持たせる。
    constexpr int kWaveformSlicesPerFrame = 12;

    // pluginType "zerostrip":
    //  - パラメータ: 画面専用のもの（ACTIVE_SLOT、EQ の BOTTOM_PANEL_OPEN と TYPE）を除く全部。
    //      スマホで開いているスロットは、スマホごとに別（プラグイン画面とも別）
    //  - メーター（スロット 5 つ分を毎回全部送る。どのスマホがどのスロットを見ていても足りるように）:
    //      vuL, vuR（dBFS）、vuChannels（1 = モノ）
    //      s1.* 〜 s5.*: unit（差さっているユニットの番号。空は -1。ほかの値はこのユニットのもの）、
    //        inPeakL, inPeakR, outPeakL, outPeakR, inRmsL, inRmsR, outRmsL, outRmsR（dBFS）、
    //        inMomentary, outMomentary（LKFS）、grDb（0 以上の dB）、detectorDb（Gate だけ。dBFS）、
    //        wfCount（このフレームの slice 数）、wfPeak0..11（リニア振幅）、wfGr0..11（0 以上の dB）
    //  - スペクトラム: 差さっている EQ を、スロットの順に Pre 256 + Post 256 バイトずつつなげたもの
    //      （どの EQ の分かは、直前のメーターのフレームの unit で分かる）
    //  - コマンド:
    //      zerostrip.insertEffect { slot: 0..4, effect: "empty" | "gate" | "comp" | "eq" | "limit" }
    //      zerostrip.moveSlot     { from: 0..4, to: 0..4 }
    //      zerostrip.resetEq      { slot: 0..4 }（全バンドを既定値に戻す）
    jmremote::JuceRemoteSession::Product makeProduct(ZeroStripAudioProcessor& processor);
}
