// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// ZeroStrip のテスト用の小道具: スロットの中身を決める。
#pragma once

#include "PluginProcessor.h"
#include "TestKit.h"

#include <array>
#include <initializer_list>
#include <memory>

namespace testkit
{
inline constexpr int kEmpty = zs::kNoUnit;
inline constexpr int gate(int n)  { return zs::unitIndex(zs::EffectType::gate, n - 1); }
inline constexpr int comp(int n)  { return zs::unitIndex(zs::EffectType::comp, n - 1); }
inline constexpr int eq(int n)    { return zs::unitIndex(zs::EffectType::eq, n - 1); }
inline constexpr int limit(int n) { return zs::unitIndex(zs::EffectType::limit, n - 1); }

using Units = std::array<int, zs::kNumSlots>;

inline ZeroStripAudioProcessor& strip(juce::AudioProcessor& p) { return dynamic_cast<ZeroStripAudioProcessor&>(p); }

// ホストのオートメーションと同じ入り口（SLOT_n）で、スロットの中身を直接決める
inline void setSlots(juce::AudioProcessor& p, const Units& units)
{
    for (int i = 0; i < zs::kNumSlots; ++i)
        setParameter(p, "SLOT_" + juce::String(i + 1),
                     static_cast<float>(zs::slotValueFromUnit(units[static_cast<size_t>(i)])));
}

inline Units getSlots(juce::AudioProcessor& p) { return strip(p).getSlots().layout(); }

inline std::unique_ptr<juce::AudioProcessor> makeStrip(const Units& units)
{
    auto p = makeProcessor();
    setSlots(*p, units);
    return p;
}
} // namespace testkit
