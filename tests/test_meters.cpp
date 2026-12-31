// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// 画面とスマホに見せる値: ユニットごとのメーターと波形、出力段の VU。
#include "StripTestKit.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <vector>

using namespace testkit;
using Catch::Matchers::WithinAbs;
using Viewer = zs::EffectUnit::Viewer;

namespace
{
constexpr double kRate = 48000.0;

std::vector<float> readWaveform(zs::EffectUnit& unit, Viewer viewer, std::vector<float>* gains = nullptr)
{
    std::vector<float> peaks(zs::WaveformTap::kFifoSize), minGains(zs::WaveformTap::kFifoSize);
    const int count = unit.waveform.read(static_cast<int>(viewer), peaks.data(), minGains.data(),
                                         zs::WaveformTap::kFifoSize, false);
    peaks.resize(static_cast<size_t>(count));
    minGains.resize(static_cast<size_t>(count));
    if (gains != nullptr)
        *gains = minGains;
    return peaks;
}
} // namespace

TEST_CASE("A unit measures its own input and output, only while someone looks", "[meters]")
{
    auto p = makeStrip({ eq(1), eq(2), kEmpty, kEmpty, kEmpty });
    setParameter(*p, "EQ1_OUTPUT_GAIN", -6.0f);
    setParameter(*p, "EQ2_OUTPUT_GAIN", -3.0f);
    auto& second = strip(*p).getUnit(eq(2));
    const auto tone = sine(kRate, 1000.0, -12.0, 24000);

    prepareAndRender(*p, tone, kRate);
    second.updateMeters();
    CHECK(second.getMeters().inPeakL == 0.0f);

    second.setViewed(Viewer::editor, true);
    render(*p, tone, 512);
    second.updateMeters();
    const auto m = second.getMeters();
    CHECK_THAT(gainToDb(m.inPeakL), WithinAbs(-18.0, 0.1));
    CHECK_THAT(gainToDb(m.outPeakR), WithinAbs(-21.0, 0.1));
    CHECK_THAT(gainToDb(m.inRmsR), WithinAbs(-21.0, 0.2));
    CHECK_THAT(m.outMomentary, WithinAbs(-21.0, 0.3));

    // スマホが見始めても、画面の値は途切れない。画面が閉じても、スマホには流れ続ける
    second.setViewed(Viewer::remote, true);
    CHECK(second.getMeters().inPeakL == m.inPeakL);
    second.setViewed(Viewer::editor, false);
    render(*p, tone, 512);
    second.updateMeters();
    CHECK_THAT(gainToDb(second.getMeters().inPeakL), WithinAbs(-18.0, 0.1));
    second.setViewed(Viewer::remote, false);
}

TEST_CASE("The reduction shown is the reduction heard", "[meters]")
{
    auto p = makeStrip({ gate(1), comp(1), limit(1), kEmpty, kEmpty });
    setParameter(*p, "GATE1_THRESHOLD", -20.0f);
    setParameter(*p, "GATE1_RATIO", 100.0f);
    setParameter(*p, "GATE1_RANGE_DB", -70.0f);
    auto& unit = strip(*p).getUnit(gate(1));
    unit.setViewed(Viewer::editor, true);
    prepareAndRender(*p, sine(kRate, 1000.0, -40.0, 48000), kRate);
    unit.updateMeters();
    CHECK_THAT(unit.gainToReductionDb(unit.getMeters().minGain), WithinAbs(70.0, 0.1)); // -60 で頭打ちにならない
    CHECK_THAT(unit.getMeters().detectorDb, WithinAbs(-40.0, 0.2));

    setParameter(*p, "GATE1_BYPASS", 1.0f);
    render(*p, sine(kRate, 1000.0, -40.0, 4800), 512);
    unit.updateMeters();
    CHECK(unit.gainToReductionDb(unit.getMeters().minGain) == 0.0f);
    unit.setViewed(Viewer::editor, false);
}

TEST_CASE("The editor and the phone each get the whole waveform", "[meters][waveform]")
{
    auto p = makeStrip({ comp(1), kEmpty, kEmpty, kEmpty, kEmpty });
    setParameter(*p, "COMP1_THRESHOLD", -30.0f);
    setParameter(*p, "COMP1_RATIO", 10.0f);
    auto& unit = strip(*p).getUnit(comp(1));
    const auto tone = sine(kRate, 1000.0, -6.0, 48000);

    unit.setViewed(Viewer::editor, true);
    prepareAndRender(*p, tone, kRate);
    unit.setViewed(Viewer::remote, true); // 途中から見る方には、見る前の分は来ない
    render(*p, tone, 512);

    std::vector<float> gains;
    const auto editor = readWaveform(unit, Viewer::editor, &gains);
    const auto phone  = readWaveform(unit, Viewer::remote);
    CHECK_THAT(static_cast<double>(editor.size()), WithinAbs(400.0, 2.0));
    CHECK_THAT(static_cast<double>(phone.size()), WithinAbs(200.0, 2.0));
    REQUIRE(phone.size() <= editor.size());
    CHECK(std::equal(phone.rbegin(), phone.rend(), editor.rbegin()));
    CHECK_THAT(gainToDb(editor.back()), WithinAbs(-6.0, 0.1));
    CHECK(gains.back() < 0.2f);
    CHECK(readWaveform(unit, Viewer::editor).empty());
    unit.setViewed(Viewer::editor, false);
    unit.setViewed(Viewer::remote, false);
}

TEST_CASE("The EQ's spectrum shows the signal before and after it", "[meters][spectrum]")
{
    auto p = makeStrip({ eq(1), kEmpty, kEmpty, kEmpty, kEmpty });
    setParameter(*p, "EQ1_OUTPUT_GAIN", -20.0f);
    auto& unit = strip(*p).getUnit(eq(1));
    unit.setViewed(Viewer::editor, true);
    // 表示は少しずつ追いつくので、画面と同じく 1 コマごとに読む
    const auto play = [&]
    {
        for (int i = 0; i < 60; ++i)
        {
            render(*p, sine(kRate, 1000.0, -6.0, 960), 480);
            unit.updateMeters();
        }
    };
    p->prepareToPlay(kRate, 480);
    play();
    const auto spectrum = unit.getSpectrum();
    REQUIRE(spectrum.numBins == 256);
    CHECK(spectrum.preGeneration > 0);
    CHECK(spectrum.postGeneration > 0);
    const auto peakOf = [&](const float* bins) { return *std::max_element(bins, bins + spectrum.numBins); };
    CHECK_THAT(peakOf(spectrum.pre) - peakOf(spectrum.post), WithinAbs(20.0, 0.5));

    // 見ていない側は計算しない
    setParameter(*p, "EQ1_ANALYZER_MODE", 2.0f);
    play();
    CHECK(unit.getSpectrum().preGeneration <= spectrum.preGeneration + 1);
    CHECK(unit.getSpectrum().postGeneration > spectrum.postGeneration + 10);
    unit.setViewed(Viewer::editor, false);
}

TEST_CASE("The VU meters read the sound that leaves the strip", "[meters][vu]")
{
    auto p = makeStrip({ kEmpty, kEmpty, kEmpty, kEmpty, kEmpty });
    setParameter(*p, "OUTPUT_GAIN", 6.0f);
    auto tone = sine(kRate, 1000.0, -18.0, 48000);
    tone.applyGain(1, 0, tone.getNumSamples(), dbToGain(-10.0));
    prepareAndRender(*p, tone, kRate);
    const auto left = strip(*p).getVuLevels();
    CHECK(left.numChannels == 2);
    CHECK_THAT(left.db[0] - left.db[1], WithinAbs(10.0, 0.1));

    setParameter(*p, "BYPASS", 1.0f);
    render(*p, tone, 512);
    CHECK_THAT(left.db[0] - strip(*p).getVuLevels().db[0], WithinAbs(6.0, 0.1));
}
