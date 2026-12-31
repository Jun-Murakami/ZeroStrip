// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

// Web デモ（WASM）用の、juce_audio_processors の代わり。
//  本物は画面やプラグイン形式まで連れてくるので WASM では使えない。plugin/src の EffectUnit・*Unit・
//  ParameterBuilder が使う分だけを同じ名前で用意し、プラグインのソースをそのままコンパイルできるようにする。
//  （include パスで、JUCE/modules より先にこのフォルダが見つかるようにしてある）
//
//  音声処理のモジュール（juce_audio_basics / juce_dsp）は本物を使う。

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace juce
{
    class ParameterID
    {
    public:
        ParameterID(const String& identifier, int /*versionHint*/) : paramID(identifier) {}
        ParameterID(const char* identifier, int /*versionHint*/) : paramID(identifier) {}
        const String& getParamID() const noexcept { return paramID; }

    private:
        String paramID;
    };

    // 値は、本物の getRawParameterValue() と同じく、正規化していないもの（dB、ms、選択肢の番号、0 / 1）
    class RangedAudioParameter
    {
    public:
        RangedAudioParameter(const ParameterID& id, NormalisableRange<float> valueRange, float defaultValue)
            : paramID(id.getParamID()), range(std::move(valueRange)), value(defaultValue)
        {
        }

        // 範囲と刻みに合わせてから入れる（本物の setValueNotifyingHost と同じ丸め）
        void setRawValue(float newValue) noexcept
        {
            value.store(range.snapToLegalValue(std::isfinite(newValue) ? newValue : range.start), std::memory_order_relaxed);
        }

        const String paramID;
        const NormalisableRange<float> range;
        std::atomic<float> value;
    };

    template <typename Derived>
    struct ParameterAttributes
    {
        Derived withLabel(const String&) const { return {}; }
        Derived withMeta(bool) const { return {}; }
        Derived withAutomatable(bool) const { return {}; }
    };
    struct AudioParameterFloatAttributes  : ParameterAttributes<AudioParameterFloatAttributes> {};
    struct AudioParameterChoiceAttributes : ParameterAttributes<AudioParameterChoiceAttributes> {};
    struct AudioParameterBoolAttributes   : ParameterAttributes<AudioParameterBoolAttributes> {};

    struct AudioParameterFloat : RangedAudioParameter
    {
        AudioParameterFloat(const ParameterID& id, const String&, NormalisableRange<float> valueRange, float defaultValue,
                            const AudioParameterFloatAttributes& = {})
            : RangedAudioParameter(id, std::move(valueRange), defaultValue)
        {
        }
    };

    struct AudioParameterChoice : RangedAudioParameter
    {
        AudioParameterChoice(const ParameterID& id, const String&, const StringArray& choices, int defaultIndex,
                             const AudioParameterChoiceAttributes& = {})
            : RangedAudioParameter(id, { 0.0f, static_cast<float>(choices.size() - 1), 1.0f }, static_cast<float>(defaultIndex))
        {
        }
    };

    struct AudioParameterBool : RangedAudioParameter
    {
        AudioParameterBool(const ParameterID& id, const String&, bool defaultValue, const AudioParameterBoolAttributes& = {})
            : RangedAudioParameter(id, { 0.0f, 1.0f, 1.0f }, defaultValue ? 1.0f : 0.0f)
        {
        }
    };

    class AudioProcessorParameterGroup
    {
    public:
        AudioProcessorParameterGroup(const String&, const String&, const String&) {}
        void addChild(std::unique_ptr<RangedAudioParameter> parameter) { parameters.push_back(std::move(parameter)); }

        std::vector<std::unique_ptr<RangedAudioParameter>> parameters;
    };

    class AudioProcessorValueTreeState
    {
    public:
        void add(std::unique_ptr<RangedAudioParameter> parameter)
        {
            byId.emplace(parameter->paramID.toStdString(), parameter.get());
            parameters.push_back(std::move(parameter));
        }
        void add(std::unique_ptr<AudioProcessorParameterGroup> group)
        {
            for (auto& parameter : group->parameters)
                add(std::move(parameter));
        }

        std::atomic<float>* getRawParameterValue(const String& id) const
        {
            const auto found = byId.find(id.toStdString());
            return found != byId.end() ? &found->second->value : nullptr;
        }

        int size() const noexcept { return static_cast<int>(parameters.size()); }
        RangedAudioParameter& at(int index) const { return *parameters[static_cast<size_t>(index)]; }

    private:
        std::vector<std::unique_ptr<RangedAudioParameter>> parameters;
        std::unordered_map<std::string, RangedAudioParameter*> byId;
    };

    // メッセージスレッドのタイマー。WASM には無いので動かさない（EffectUnit::updateMeters は strip_engine.h が呼ぶ）
    class TimedCallback
    {
    public:
        explicit TimedCallback(std::function<void()>) {}
        void startTimerHz(int) noexcept { running = true; }
        void stopTimer() noexcept { running = false; }
        bool isTimerRunning() const noexcept { return running; }

    private:
        bool running = false;
    };
} // namespace juce
