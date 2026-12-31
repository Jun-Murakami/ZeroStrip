// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// 5 つのスロット: 既定の並び、通る順番、差し替えと並べ替え、鳴っている間の切り替え、出力段。
#include "StripTestKit.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

using namespace testkit;
using Catch::Matchers::WithinAbs;
using zs::EffectType;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBlock = 128;
constexpr Units kNothing { kEmpty, kEmpty, kEmpty, kEmpty, kEmpty };

// 鳴らしながら、changeAt サンプル目のブロックの前で change を呼ぶ
Buffer renderWithChange(juce::AudioProcessor& p, const Buffer& input, int changeAt, const std::function<void()>& change)
{
    jassert(changeAt % kBlock == 0);
    p.prepareToPlay(kRate, kBlock);
    Buffer output(input.getNumChannels(), input.getNumSamples());
    const auto part = [&](int start, int length)
    {
        Buffer in(input.getNumChannels(), length);
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            in.copyFrom(ch, 0, input, ch, start, length);
        const auto out = render(p, in, kBlock);
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            output.copyFrom(ch, start, out, ch, 0, length);
    };
    part(0, changeAt);
    change();
    part(changeAt, input.getNumSamples() - changeAt);
    return output;
}

// 200 Hz の正弦波の 1 周期ごとに、隣り合うサンプルの差の最大を、その周期の音量の正弦波が持つはずの差で割ったもの。
//  滑らかなら 1 前後。段差（プチッという音）があると、ずっと大きくなる
constexpr double kHz = 200.0;
constexpr int kPeriod = 240;
double roughness(const Buffer& b, int start, int end)
{
    double worst = 0.0;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int from = start; from + kPeriod < end; from += kPeriod)
        {
            double step = 0.0;
            for (int i = from + 1; i <= from + kPeriod; ++i)
                step = std::max(step, static_cast<double>(std::abs(b.getSample(ch, i) - b.getSample(ch, i - 1))));
            const double amplitude = b.getMagnitude(ch, from, kPeriod);
            worst = std::max(worst, step / (amplitude * juce::MathConstants<double>::twoPi * kHz / kRate));
        }
    return worst;
}
} // namespace

TEST_CASE("A new strip has Gate, Comp, EQ, Limit and an empty slot", "[slots]")
{
    auto p = makeProcessor();
    CHECK(getSlots(*p) == Units { gate(1), comp(1), eq(1), limit(1), kEmpty });
}

TEST_CASE("An empty strip passes the audio through untouched", "[slots][audio]")
{
    auto p = makeStrip(kNothing);
    const auto input = noise(-1.0, 48000);
    CHECK(identical(prepareAndRender(*p, input, kRate), input));
}

TEST_CASE("The audio goes through the slots from left to right", "[slots][audio]")
{
    const auto input = sine(kRate, 1000.0, -6.0, 48000);
    const auto levelWith = [&](const Units& units)
    {
        auto p = makeStrip(units);
        setParameter(*p, "EQ1_OUTPUT_GAIN", 12.0f);
        setParameter(*p, "LIMIT1_MODE", 0.0f);
        return peakDb(prepareAndRender(*p, input, kRate), 24000);
    };
    // リミッターが後なら 0 dB で止まり、先なら、その後で 12 dB 上がる
    CHECK_THAT(levelWith({ eq(1), kEmpty, limit(1), kEmpty, kEmpty }), WithinAbs(0.0, 0.05));
    CHECK_THAT(levelWith({ kEmpty, limit(1), kEmpty, kEmpty, eq(1) }), WithinAbs(6.0, 0.05));
}

TEST_CASE("Empty slots between the effects make no difference", "[slots][audio]")
{
    const auto input = noise(-3.0, 24000);
    auto together = makeStrip({ comp(1), limit(1), kEmpty, kEmpty, kEmpty });
    auto apart    = makeStrip({ kEmpty, comp(1), kEmpty, kEmpty, limit(1) });
    for (auto* p : { together.get(), apart.get() })
    {
        setParameter(*p, "COMP1_THRESHOLD", -30.0f);
        setParameter(*p, "COMP1_RATIO", 4.0f);
        setParameter(*p, "LIMIT1_THRESHOLD", -12.0f);
    }
    CHECK(identical(prepareAndRender(*together, input, kRate), prepareAndRender(*apart, input, kRate)));
}

TEST_CASE("One unit in two slots runs once, in the first", "[slots]")
{
    auto p = makeStrip({ eq(1), eq(1), kEmpty, eq(1), kEmpty });
    setParameter(*p, "EQ1_OUTPUT_GAIN", -6.0f);
    CHECK(getSlots(*p) == Units { eq(1), kEmpty, kEmpty, kEmpty, kEmpty });
    CHECK_THAT(peakDb(prepareAndRender(*p, sine(kRate, 1000.0, -6.0, 9600), kRate), 4800), WithinAbs(-12.0, 0.05));
}

TEST_CASE("Putting in an effect takes a free unit with its default settings", "[slots][edit]")
{
    auto p = makeProcessor();
    auto& slots = strip(*p).getSlots();
    setParameter(*p, "COMP1_THRESHOLD", -40.0f);
    setParameter(*p, "COMP2_THRESHOLD", -30.0f); // 前に使ったときの設定が残っている
    setParameter(*p, "COMP2_BYPASS", 1.0f);

    slots.insert(4, EffectType::comp);
    CHECK(getSlots(*p) == Units { gate(1), comp(1), eq(1), limit(1), comp(2) });
    CHECK(getParameter(*p, "COMP2_THRESHOLD") == 0.0f);
    CHECK(getParameter(*p, "COMP2_BYPASS") == 0.0f);
    CHECK(getParameter(*p, "COMP1_THRESHOLD") == -40.0f);
    CHECK(slots.getActiveSlot() == 4);

    // 同じ種類をもう一度選んでも、設定は消えない
    slots.insert(1, EffectType::comp);
    CHECK(getSlots(*p) == Units { gate(1), comp(1), eq(1), limit(1), comp(2) });
    CHECK(getParameter(*p, "COMP1_THRESHOLD") == -40.0f);
    CHECK(slots.getActiveSlot() == 1);

    slots.insert(1, std::nullopt);
    CHECK(getSlots(*p) == Units { gate(1), kEmpty, eq(1), limit(1), comp(2) });

    // 空いた番号から使う。5 スロットとも同じエフェクトにもできる
    for (int i = 0; i < zs::kNumSlots; ++i)
        slots.insert(i, EffectType::comp);
    CHECK(getSlots(*p) == Units { comp(1), comp(3), comp(4), comp(5), comp(2) });
}

TEST_CASE("Moving a slot keeps the settings, and the open slot follows", "[slots][edit]")
{
    auto p = makeProcessor();
    auto& slots = strip(*p).getSlots();
    setParameter(*p, "GATE1_THRESHOLD", -33.0f);
    slots.setActiveSlot(2); // EQ

    slots.move(0, 3);
    CHECK(getSlots(*p) == Units { comp(1), eq(1), limit(1), gate(1), kEmpty });
    CHECK(slots.getActiveSlot() == 1);
    CHECK(getParameter(*p, "GATE1_THRESHOLD") == -33.0f);

    slots.move(1, 4);
    CHECK(getSlots(*p) == Units { comp(1), limit(1), gate(1), kEmpty, eq(1) });
    CHECK(slots.getActiveSlot() == 4);
    slots.move(4, 0);
    CHECK(getSlots(*p) == Units { eq(1), comp(1), limit(1), gate(1), kEmpty });
    CHECK(slots.getActiveSlot() == 0);

    slots.move(2, 2);
    slots.move(-1, 2);
    slots.move(0, 5);
    CHECK(getSlots(*p) == Units { eq(1), comp(1), limit(1), gate(1), kEmpty });
}

TEST_CASE("Reset EQ puts the bands of that EQ back, and leaves the rest", "[slots][edit]")
{
    auto p = makeProcessor();
    setParameter(*p, "EQ1_BAND3_GAIN", 5.0f);
    setParameter(*p, "EQ1_BAND3_ON", 0.0f);
    setParameter(*p, "EQ1_OUTPUT_GAIN", -4.0f);
    setParameter(*p, "EQ2_BAND3_GAIN", 7.0f);
    strip(*p).getSlots().resetEqBands(eq(1));
    CHECK(getParameter(*p, "EQ1_BAND3_GAIN") == 0.0f);
    CHECK(parameter(*p, "EQ1_BAND3_ON").getValue() == parameter(*p, "EQ1_BAND3_ON").getDefaultValue());
    CHECK(getParameter(*p, "EQ1_OUTPUT_GAIN") == -4.0f);
    CHECK(getParameter(*p, "EQ2_BAND3_GAIN") == 7.0f);
}

TEST_CASE("Changing the slots while playing makes no click and no gap", "[slots][audio]")
{
    const Units before { eq(1), comp(1), limit(1), kEmpty, kEmpty };
    const auto [name, after] = GENERATE(table<const char*, Units>({
        { "remove", Units { kEmpty, comp(1), limit(1), kEmpty, kEmpty } },
        { "insert", Units { eq(1), eq(2), comp(1), limit(1), kEmpty } },
        { "replace", Units { eq(2), comp(1), limit(1), kEmpty, kEmpty } },
        { "swap", Units { comp(1), eq(1), limit(1), kEmpty, kEmpty } },
        { "reverse", Units { limit(1), comp(1), eq(1), kEmpty, kEmpty } },
        { "empty everything", kNothing } }));
    CAPTURE(name);
    const auto prepare = [](juce::AudioProcessor& p)
    {
        setParameter(p, "EQ1_OUTPUT_GAIN", 6.0f);
        setParameter(p, "EQ2_OUTPUT_GAIN", -6.0f);
        setParameter(p, "COMP1_THRESHOLD", -30.0f);
        setParameter(p, "COMP1_RATIO", 2.0f);
        setParameter(p, "LIMIT1_MODE", 0.0f);
        setParameter(p, "LIMIT1_THRESHOLD", -12.0f);
    };
    constexpr int kChange = 24000 - 24000 % kBlock;
    // 並びを変えた後、コンプとリミッターが新しい音量に落ち着くまで待つ
    const auto input = sine(kRate, kHz, -12.0, 5 * 48000);

    auto p = makeStrip(before);
    prepare(*p);
    const auto output = renderWithChange(*p, input, kChange, [&] { setSlots(*p, after); });
    REQUIRE(allFinite(output));
    CHECK(roughness(output, kChange - 4800, kChange) < 1.2);
    CHECK(roughness(output, kChange, kChange + 9600) < 1.6);

    // どの周期の音も、並びの前後と途中の素通しの音（いちばん小さいもので -24 dB）より、ずっと下がることはない
    double lowest = 0.0;
    for (int start = kChange; start < kChange + 9600; start += kPeriod)
        lowest = std::min(lowest, peakDb(output, 0, start, kPeriod));
    CHECK(lowest > -25.0);

    // 落ち着いた後は、初めからその並びだったのと同じ音
    auto fresh = makeStrip(after);
    prepare(*fresh);
    const auto expected = prepareAndRender(*fresh, input, kRate, kBlock);
    CHECK_THAT(rmsDb(output, 0, 4 * 48000), WithinAbs(rmsDb(expected, 0, 4 * 48000), 0.05));
}

TEST_CASE("Effects that stay in order are not touched by a change elsewhere", "[slots][audio]")
{
    // 空のスロットを動かしただけ・位置が変わっただけなら、音は 1 サンプルも変わらない
    const auto input = noise(-6.0, 48000);
    const auto prepare = [](juce::AudioProcessor& p)
    {
        setParameter(p, "COMP1_THRESHOLD", -30.0f);
        setParameter(p, "COMP1_RATIO", 4.0f);
    };
    auto p = makeStrip({ comp(1), limit(1), kEmpty, kEmpty, kEmpty });
    auto same = makeStrip({ comp(1), limit(1), kEmpty, kEmpty, kEmpty });
    prepare(*p);
    prepare(*same);
    const auto output = renderWithChange(*p, input, 12800, [&] { setSlots(*p, { kEmpty, comp(1), kEmpty, kEmpty, limit(1) }); });
    CHECK(identical(output, prepareAndRender(*same, input, kRate, kBlock)));
}

TEST_CASE("Output gain comes after the slots", "[strip][audio]")
{
    auto p = makeStrip({ limit(1), kEmpty, kEmpty, kEmpty, kEmpty });
    setParameter(*p, "LIMIT1_MODE", 0.0f);
    setParameter(*p, "LIMIT1_THRESHOLD", -6.0f);
    setParameter(*p, "OUTPUT_GAIN", 6.0f);
    CHECK_THAT(peakDb(prepareAndRender(*p, sine(kRate, 1000.0, -3.0, 48000), kRate), 24000), WithinAbs(6.0, 0.05));
}

TEST_CASE("Listening to the gate's sidechain is not saved", "[strip][state]")
{
    auto p = makeProcessor();
    setParameter(*p, "GATE3_SC_LISTEN", 1.0f);
    setParameter(*p, "GATE3_SIDECHAIN", 1.0f);
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto restored = makeProcessor();
    restored->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(getParameter(*restored, "GATE3_SC_LISTEN") == 0.0f);
    CHECK(getParameter(*restored, "GATE3_SIDECHAIN") == 1.0f);
}
