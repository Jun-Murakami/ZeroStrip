// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// 1 台ずつのエフェクト: 元の製品と同じパラメータを持ち、自分の設定だけで動くこと。
#include "StripTestKit.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

using namespace testkit;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kRate = 48000.0;

juce::StringArray readLines(const juce::String& name)
{
    juce::StringArray lines;
    const auto file = juce::File(TESTS_SOURCE_DIR).getChildFile(name);
    REQUIRE(file.existsAsFile());
    lines.addLines(file.loadFileAsString());
    lines.removeEmptyStrings();
    return lines;
}
} // namespace

// tests/effects/*.txt は、元の製品の tests/parameters.txt をそのまま写したもの
TEST_CASE("Every unit has the parameters of its product", "[effects][snapshot]")
{
    const auto [file, name, idPrefix] = GENERATE(table<const char*, const char*, const char*>({
        { "effects/gate.txt", "Gate", "GATE" }, { "effects/comp.txt", "Comp", "COMP" },
        { "effects/eq.txt", "EQ", "EQ" }, { "effects/limit.txt", "Limit", "LIMIT" } }));
    CAPTURE(file);
    const auto product = readLines(file);
    const auto ours = readLines("parameters.txt");

    for (int n = 1; n <= zs::kInstancesPerType; ++n)
    {
        const auto id = juce::String(idPrefix) + juce::String(n) + "_";
        juce::StringArray unit;
        for (const auto& line : ours)
            if (line.startsWith(id))
                unit.add(line.substring(id.length()).replace(" | " + juce::String(name) + " " + juce::String(n) + " ", " | "));
        CAPTURE(n);
        REQUIRE(unit.size() == product.size());
        for (int i = 0; i < unit.size(); ++i)
            CHECK(unit[i] == product[i]);
    }
}

TEST_CASE("Two units of one effect have their own settings", "[effects]")
{
    auto p = makeStrip({ eq(1), eq(2), kEmpty, kEmpty, kEmpty });
    setParameter(*p, "EQ1_OUTPUT_GAIN", -6.0f);
    setParameter(*p, "EQ2_OUTPUT_GAIN", -3.0f);
    const auto input = sine(kRate, 1000.0, -12.0, 9600);
    CHECK_THAT(peakDb(prepareAndRender(*p, input, kRate), 4800), WithinAbs(-21.0, 0.05));

    setParameter(*p, "EQ1_BYPASS", 1.0f);
    CHECK_THAT(peakDb(prepareAndRender(*p, input, kRate), 4800), WithinAbs(-15.0, 0.05));
    // 差していない台の設定は、音に出ない
    setParameter(*p, "EQ3_OUTPUT_GAIN", -24.0f);
    CHECK_THAT(peakDb(prepareAndRender(*p, input, kRate), 4800), WithinAbs(-15.0, 0.05));
}

TEST_CASE("Each effect does its job in any slot", "[effects]")
{
    const int slot = GENERATE(0, 2, 4);
    CAPTURE(slot);
    Units units { kEmpty, kEmpty, kEmpty, kEmpty, kEmpty };
    const auto inSlot = [&](int unit)
    {
        units[static_cast<size_t>(slot)] = unit;
        return makeStrip(units);
    };
    const auto quiet = sine(kRate, 1000.0, -40.0, 48000);
    const auto loud  = sine(kRate, 1000.0, -6.0, 48000);

    auto g = inSlot(gate(2));
    setParameter(*g, "GATE2_THRESHOLD", -20.0f);
    setParameter(*g, "GATE2_RATIO", 100.0f);
    setParameter(*g, "GATE2_RANGE_DB", -30.0f);
    CHECK_THAT(peakDb(prepareAndRender(*g, quiet, kRate), 40000), WithinAbs(-70.0, 0.5));
    CHECK_THAT(peakDb(prepareAndRender(*g, loud, kRate), 40000), WithinAbs(-6.0, 0.1));

    auto c = inSlot(comp(3));
    setParameter(*c, "COMP3_THRESHOLD", -26.0f);
    setParameter(*c, "COMP3_RATIO", 4.0f);
    CHECK_THAT(peakDb(prepareAndRender(*c, quiet, kRate), 40000), WithinAbs(-40.0, 0.1));
    CHECK(peakDb(prepareAndRender(*c, loud, kRate), 40000) < -17.0);

    auto e = inSlot(eq(1));
    setParameter(*e, "EQ1_BAND5_ON", 1.0f);
    setParameter(*e, "EQ1_BAND5_FREQ", 1000.0f);
    setParameter(*e, "EQ1_BAND5_GAIN", 6.0f);
    CHECK_THAT(peakDb(prepareAndRender(*e, quiet, kRate), 40000), WithinAbs(-34.0, 0.1));

    auto l = inSlot(limit(5));
    setParameter(*l, "LIMIT5_MODE", 0.0f);
    setParameter(*l, "LIMIT5_THRESHOLD", -12.0f);
    setParameter(*l, "LIMIT5_OUTPUT_GAIN", -3.0f);
    CHECK_THAT(peakDb(prepareAndRender(*l, loud, kRate), 40000), WithinAbs(-3.0, 0.1));
}

TEST_CASE("The sidechain input reaches every effect that listens to it, unchanged", "[effects][sidechain]")
{
    auto p = makeStrip({ comp(1), gate(1), comp(2), kEmpty, kEmpty });
    auto buses = p->getBusesLayout();
    buses.inputBuses.getReference(1) = juce::AudioChannelSet::stereo();
    REQUIRE(p->setBusesLayout(buses));

    // Comp 1 の SC フィルタがバスそのものに掛かってしまうと、Comp 2 には低い音のキーが届かない
    for (const auto* id : { "COMP1", "COMP2" })
    {
        setParameter(*p, juce::String(id) + "_SIDECHAIN", 1.0f);
        setParameter(*p, juce::String(id) + "_THRESHOLD", -30.0f);
        setParameter(*p, juce::String(id) + "_RATIO", 10.0f);
    }
    setParameter(*p, "COMP1_SC_HPF_HZ", 8000.0f);
    setParameter(*p, "COMP1_SC_HPF_SLOPE", 3.0f);

    const auto input = sine(kRate, 1000.0, -20.0, 48000);
    const auto key   = sine(kRate, 80.0, -6.0, 48000);
    const auto none  = silence(48000);
    CHECK_THAT(peakDb(prepareAndRender(*p, input, kRate, 512, &none), 40000), WithinAbs(-20.0, 0.1));
    CHECK(peakDb(prepareAndRender(*p, input, kRate, 512, &key), 40000) < -35.0);
}
