// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_core/juce_core.h>

#include <array>

namespace zs
{
    inline constexpr int kNumSlots = 5;

    // 並びは SLOT_n の選択肢・スマホの commands・画面の effects/types.ts と揃える（保存された値の意味なので、変えない）
    enum class EffectType { gate = 0, comp, eq, limit };
    inline constexpr int kNumEffectTypes = 4;

    // どのエフェクトも、全スロットに同時に差せる数だけ用意しておく
    inline constexpr int kInstancesPerType = kNumSlots;
    inline constexpr int kNumUnits = kNumEffectTypes * kInstancesPerType;

    struct EffectInfo
    {
        const char* name;     // 画面とパラメータ名（製品名から Zero を省いたもの）
        const char* idPrefix; // パラメータ ID の頭
    };

    inline constexpr std::array<EffectInfo, kNumEffectTypes> kEffects { {
        { "Gate", "GATE" }, { "Comp", "COMP" }, { "EQ", "EQ" }, { "Limit", "LIMIT" },
    } };

    // ユニット = エフェクト 1 台。番号は 種類 * 5 + 何台目か（0 から）
    inline constexpr int kNoUnit = -1;

    constexpr int unitIndex(EffectType type, int instance) noexcept
    {
        return static_cast<int>(type) * kInstancesPerType + instance;
    }
    constexpr EffectType unitType(int unit) noexcept { return static_cast<EffectType>(unit / kInstancesPerType); }
    constexpr int unitInstance(int unit) noexcept { return unit % kInstancesPerType; }

    inline const EffectInfo& effectInfo(EffectType type) noexcept { return kEffects[static_cast<size_t>(type)]; }

    // "GATE1_" など
    inline juce::String unitIdPrefix(int unit)
    {
        return juce::String(effectInfo(unitType(unit)).idPrefix) + juce::String(unitInstance(unit) + 1) + "_";
    }
    // "Gate 1" など
    inline juce::String unitName(int unit)
    {
        return juce::String(effectInfo(unitType(unit)).name) + " " + juce::String(unitInstance(unit) + 1);
    }

    // スロットの順に並んだユニットの番号（空は kNoUnit）
    using SlotLayout = std::array<int, kNumSlots>;

    // SLOT_n の値（0 = Empty）と、ユニットの番号
    constexpr int unitFromSlotValue(int value) noexcept
    {
        return value >= 1 && value <= kNumUnits ? value - 1 : kNoUnit;
    }
    constexpr int slotValueFromUnit(int unit) noexcept { return unit + 1; }

    // 同じユニットが 2 つのスロットに入っていたら、後ろの方は空とみなす（オートメーションでは起きうる）
    inline SlotLayout withoutDuplicates(SlotLayout layout) noexcept
    {
        for (size_t i = 0; i < layout.size(); ++i)
            for (size_t j = 0; j < i; ++j)
                if (layout[i] == layout[j])
                    layout[i] = kNoUnit;
        return layout;
    }
} // namespace zs
