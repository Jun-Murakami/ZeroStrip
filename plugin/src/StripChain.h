// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <memory>
#include <vector>

#include "effects/EffectUnit.h"

namespace zs
{
    // 5 スロットを順に通す。audio thread だけが触る（prepare を除く）。
    //
    //  鳴っている間に中身や順番が変わっても、プチッと鳴らないし、音も途切れない:
    //   1. 外すもの・動かすものを、10 ms かけてその場の「処理前の音」へ戻す
    //   2. 並びを入れ替える
    //   3. 入ってきたものを、10 ms かけて「処理した音」へ戻す
    //  動かないものは、ずっと処理したまま（位置は残りのものとの順番で決まる）。
    class StripChain
    {
    public:
        static constexpr double kFadeSeconds = 0.01;

        explicit StripChain(std::vector<std::unique_ptr<EffectUnit>>& units);

        // 始まりはクロスフェードせず、いまの並びで始める
        void prepare(double sampleRate, int numChannels, int maxBlockSize, const SlotLayout& layout);
        void process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& sidechain, bool offline,
                     const SlotLayout& wanted);

        // いま音が通っている並び（空のスロットは詰める）。テスト用
        std::vector<int> getActiveUnits() const { return { order.begin(), order.begin() + orderSize }; }

    private:
        using Order = std::array<int, kNumSlots>;

        void setTarget(const SlotLayout& layout) noexcept;
        void startLeaving() noexcept;
        void switchOrderIfReady();
        bool isInOrder(int unit) const noexcept;

        std::vector<std::unique_ptr<EffectUnit>>& units;

        Order order {}, targetOrder {}; // 先頭から orderSize / targetSize 個だけ有効
        int orderSize = 0, targetSize = 0;
        SlotLayout target {};
        bool switching = false;

        // 0 = 処理前の音、1 = 処理した音
        std::array<juce::LinearSmoothedValue<float>, kNumUnits> presence;
        juce::AudioBuffer<float> dry;
    };
} // namespace zs
