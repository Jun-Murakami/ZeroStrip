// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "StripChain.h"

#include <algorithm>

namespace zs
{
    namespace
    {
        // 並びが変わっても動かさずに済むもの = 2 つの並びの、いちばん長い共通の部分列。
        //  5 個までなので、全部の組み合わせを試す。a のどれを残すかを bit で返す
        unsigned stationaryUnits(const std::array<int, kNumSlots>& a, int sizeA, const std::array<int, kNumSlots>& b,
                                 int sizeB) noexcept
        {
            unsigned best = 0;
            int bestCount = 0;
            for (unsigned kept = 0; kept < (1u << sizeA); ++kept)
            {
                int count = 0, position = 0;
                bool inOrder = true;
                for (int i = 0; i < sizeA && inOrder; ++i)
                {
                    if ((kept & (1u << i)) == 0)
                        continue;
                    while (position < sizeB && b[static_cast<size_t>(position)] != a[static_cast<size_t>(i)])
                        ++position;
                    inOrder = position++ < sizeB;
                    ++count;
                }
                if (inOrder && count > bestCount)
                {
                    best = kept;
                    bestCount = count;
                }
            }
            return best;
        }
    } // namespace

    StripChain::StripChain(std::vector<std::unique_ptr<EffectUnit>>& newUnits) : units(newUnits) {}

    void StripChain::setTarget(const SlotLayout& layout) noexcept
    {
        target = layout;
        targetSize = 0;
        for (const int unit : layout)
            if (unit != kNoUnit)
                targetOrder[static_cast<size_t>(targetSize++)] = unit;
    }

    bool StripChain::isInOrder(int unit) const noexcept
    {
        return std::find(order.begin(), order.begin() + orderSize, unit) != order.begin() + orderSize;
    }

    void StripChain::prepare(double sampleRate, int numChannels, int maxBlockSize, const SlotLayout& layout)
    {
        for (auto& unit : units)
            unit->prepare(sampleRate, numChannels, maxBlockSize);
        dry.setSize(numChannels, maxBlockSize);

        setTarget(layout);
        order = targetOrder;
        orderSize = targetSize;
        switching = false;
        for (int unit = 0; unit < kNumUnits; ++unit)
        {
            auto& share = presence[static_cast<size_t>(unit)];
            share.reset(sampleRate, kFadeSeconds);
            share.setCurrentAndTargetValue(isInOrder(unit) ? 1.0f : 0.0f);
        }
    }

    // 外すもの・動かすものを処理前の音へ向ける。途中で並びが元に戻ったものは、そのまま処理した音へ戻る
    void StripChain::startLeaving() noexcept
    {
        const unsigned kept = stationaryUnits(order, orderSize, targetOrder, targetSize);
        for (int i = 0; i < orderSize; ++i)
            presence[static_cast<size_t>(order[static_cast<size_t>(i)])].setTargetValue((kept & (1u << i)) != 0 ? 1.0f : 0.0f);
        switching = true;
    }

    void StripChain::switchOrderIfReady()
    {
        for (int i = 0; i < orderSize; ++i)
        {
            const auto& share = presence[static_cast<size_t>(order[static_cast<size_t>(i)])];
            if (share.getTargetValue() == 0.0f && share.isSmoothing())
                return;
        }

        for (int i = 0; i < targetSize; ++i)
        {
            const int unit = targetOrder[static_cast<size_t>(i)];
            if (! isInOrder(unit))
            {
                units[static_cast<size_t>(unit)]->insertIntoRunningAudio();
                presence[static_cast<size_t>(unit)].setCurrentAndTargetValue(0.0f);
            }
        }
        order = targetOrder;
        orderSize = targetSize;
        for (int i = 0; i < orderSize; ++i)
            presence[static_cast<size_t>(order[static_cast<size_t>(i)])].setTargetValue(1.0f);
        switching = false;
    }

    void StripChain::process(juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>& sidechain, bool offline,
                             const SlotLayout& wanted)
    {
        if (wanted != target)
        {
            setTarget(wanted);
            startLeaving();
        }
        if (switching)
            switchOrderIfReady();

        const int numChannels = buffer.getNumChannels();
        const int numSamples  = buffer.getNumSamples();
        for (int i = 0; i < orderSize; ++i)
        {
            const int index = order[static_cast<size_t>(i)];
            auto& share = presence[static_cast<size_t>(index)];
            if (! share.isSmoothing())
            {
                // 戻し終わって、入れ替えを待っているものは、もう音に関わらない
                if (share.getTargetValue() > 0.0f)
                    units[static_cast<size_t>(index)]->process(buffer, sidechain, offline);
                continue;
            }

            if (dry.getNumSamples() < numSamples || dry.getNumChannels() < numChannels)
                dry.setSize(numChannels, numSamples, false, false, true);
            for (int ch = 0; ch < numChannels; ++ch)
                dry.copyFrom(ch, 0, buffer, ch, 0, numSamples);
            units[static_cast<size_t>(index)]->process(buffer, sidechain, offline);
            for (int n = 0; n < numSamples; ++n)
            {
                const float wet = share.getNextValue();
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    const float before = dry.getReadPointer(ch)[n];
                    auto& sample = buffer.getWritePointer(ch)[n];
                    sample = before + (sample - before) * wet;
                }
            }
        }
    }
} // namespace zs
