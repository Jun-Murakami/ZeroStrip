// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <optional>

#include "effects/EffectTypes.h"

namespace zs
{
    // スロットの中身を変える操作。プラグインの画面とスマホが、同じここを通る（メッセージスレッド専用。layout だけはどこからでも）。
    //  1 回の操作で SLOT_n がいくつも変わるので、変え終わるまで audio thread には前の並びを見せ続ける。
    class SlotEditor
    {
    public:
        explicit SlotEditor(juce::AudioProcessorValueTreeState& state);

        // いまの並び。audio thread からも呼べる
        SlotLayout layout() const noexcept;
        bool isEditing() const noexcept { return editDepth.load(std::memory_order_acquire) > 0; }

        // まとめて変えている間（セッションの読み込みなど）の印
        struct ScopedEdit
        {
            explicit ScopedEdit(SlotEditor& editor) : depth(editor.editDepth) { depth.fetch_add(1, std::memory_order_acq_rel); }
            ~ScopedEdit() { depth.fetch_sub(1, std::memory_order_acq_rel); }
            std::atomic<int>& depth;
            JUCE_DECLARE_NON_COPYABLE(ScopedEdit)
        };

        // slot にエフェクトを差し込む（nullopt = 空にする）。設定はそのエフェクトの既定値から始まる。
        //  同じ種類がもう入っていれば何もしない。どれも、差し込んだスロットを画面で開いた状態にする
        void insert(int slot, std::optional<EffectType> effect);
        // from を抜いて to に入れ、間を詰める。画面で開いているエフェクトは、動いた先でも開いたまま
        void move(int from, int to);
        void setActiveSlot(int slot);
        int  getActiveSlot() const noexcept;

        // 全 11 バンドの ON / FREQ / GAIN / Q / SLOPE を既定値に戻す（ZeroEQ の Reset All と同じ。TYPE はそのまま）
        void resetEqBands(int unit);

    private:
        void setSlot(int slot, int unit);
        // ホストには、つまみを 1 回動かしたのと同じに見える。値が変わらないものは触らない
        static void setNormalised(juce::RangedAudioParameter& parameter, float value);
        void resetUnit(int unit);

        juce::AudioProcessorValueTreeState& state;
        std::array<std::atomic<float>*, kNumSlots> slots {};
        std::atomic<float>& activeSlot;
        std::atomic<int> editDepth { 0 };

        JUCE_DECLARE_NON_COPYABLE(SlotEditor)
    };
} // namespace zs
