// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <memory>

#include "EffectTypes.h"

namespace zs
{
    // 1 台分のパラメータを、"GATE1_" と "Gate 1 " を頭に付けて作る。
    //  範囲・既定値・選択肢は元の製品と同じにすること（tests/effects/*.txt と照らすテストがある）。
    class ParameterBuilder
    {
    public:
        explicit ParameterBuilder(int unit)
            : idPrefix(unitIdPrefix(unit)),
              namePrefix(unitName(unit) + " "),
              group(std::make_unique<juce::AudioProcessorParameterGroup>(unitIdPrefix(unit).dropLastCharacters(1),
                                                                         unitName(unit), " | "))
        {
        }

        void addFloat(const juce::ParameterID& id, const juce::String& name, juce::NormalisableRange<float> range,
                      float defaultValue, const juce::String& label = {})
        {
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                withPrefix(id), namePrefix + name, std::move(range), defaultValue,
                juce::AudioParameterFloatAttributes().withLabel(label)));
        }

        void addChoice(const juce::ParameterID& id, const juce::String& name, const juce::StringArray& choices,
                       int defaultIndex)
        {
            group->addChild(std::make_unique<juce::AudioParameterChoice>(withPrefix(id), namePrefix + name, choices, defaultIndex));
        }

        void addBool(const juce::ParameterID& id, const juce::String& name, bool defaultValue)
        {
            group->addChild(std::make_unique<juce::AudioParameterBool>(withPrefix(id), namePrefix + name, defaultValue));
        }

        // 画面の状態だけを表すもの（オートメーションの一覧に出さない）
        void addViewChoice(const juce::ParameterID& id, const juce::String& name, const juce::StringArray& choices,
                           int defaultIndex)
        {
            group->addChild(std::make_unique<juce::AudioParameterChoice>(
                withPrefix(id), namePrefix + name, choices, defaultIndex,
                juce::AudioParameterChoiceAttributes().withMeta(true).withAutomatable(false)));
        }

        void addViewBool(const juce::ParameterID& id, const juce::String& name, bool defaultValue)
        {
            group->addChild(std::make_unique<juce::AudioParameterBool>(
                withPrefix(id), namePrefix + name, defaultValue,
                juce::AudioParameterBoolAttributes().withMeta(true).withAutomatable(false)));
        }

        static juce::NormalisableRange<float> linear(float start, float end) { return { start, end, 0.1f }; }

        // 対数の目盛り。どの 10 倍も同じ幅になる
        static juce::NormalisableRange<float> logarithmic(float start, float end)
        {
            return { start, end,
                     [](float a, float b, float t) { return a * std::pow(b / a, t); },
                     [](float a, float b, float v) { return std::log(v / a) / std::log(b / a); },
                     [](float a, float b, float v) { return juce::jlimit(a, b, v); } };
        }

        std::unique_ptr<juce::AudioProcessorParameterGroup> takeGroup() { return std::move(group); }

    private:
        juce::ParameterID withPrefix(const juce::ParameterID& id) const
        {
            return { idPrefix + id.getParamID(), 1 }; // 新しい製品なので、版（AU の並び）は全部 1
        }

        const juce::String idPrefix, namePrefix;
        std::unique_ptr<juce::AudioProcessorParameterGroup> group;
    };
} // namespace zs
