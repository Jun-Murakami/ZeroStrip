// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "ZeroStripRemote.h"

#include "../ParameterIDs.h"
#include "../PluginProcessor.h"
#include "../effects/eq/ParameterIDs.h"
#include "../effects/eq/dsp/Analyzer.h"
#include "Version.h"

#include <algorithm>
#include <array>
#include <optional>

namespace zs::remote
{
    namespace
    {
        using Viewer = EffectUnit::Viewer;

        constexpr int kSpectrumBins = 256;
        static_assert(ze::dsp::Analyzer::kNumDisplayBins == kSpectrumBins,
                      "Spectrum256 expects 256 display bins: resample here if the Analyzer changes");
        constexpr size_t kSpectrumBytes = 2 * static_cast<size_t>(kSpectrumBins); // Pre + Post

        // 1 スロット分の並び。readSlot と揃える
        std::vector<std::string> slotFields()
        {
            std::vector<std::string> fields = {
                "unit", "inPeakL", "inPeakR", "outPeakL", "outPeakR", "inRmsL", "inRmsR", "outRmsL", "outRmsR",
                "inMomentary", "outMomentary", "grDb", "detectorDb", "wfCount",
            };
            for (const auto* name : { "wfPeak", "wfGr" })
                for (int i = 0; i < kWaveformSlicesPerFrame; ++i)
                    fields.push_back(name + std::to_string(i));
            return fields;
        }

        std::vector<std::string> levelFields()
        {
            std::vector<std::string> fields = { "vuL", "vuR", "vuChannels" };
            const auto perSlot = slotFields();
            for (int slot = 1; slot <= kNumSlots; ++slot)
                for (const auto& field : perSlot)
                    fields.push_back("s" + std::to_string(slot) + "." + field);
            return fields;
        }

        bool isExposed(const juce::String& id)
        {
            if (id == zs::id::ACTIVE_SLOT.getParamID() || id.endsWith("_" + ze::id::BOTTOM_PANEL_OPEN.getParamID()))
                return false;
            // EQ の TYPE はバンドごとに決まっていて、どの画面でも変えられない
            return ! (id.contains("_BAND") && id.endsWith("_TYPE"));
        }

        // スマホに送っている間、差さっているユニットを測り続ける（メッセージスレッド専用）
        class Feed
        {
        public:
            explicit Feed(ZeroStripAudioProcessor& p) : processor(p) {}

            void setStreaming(bool shouldStream)
            {
                streaming = shouldStream;
                watch(shouldStream ? processor.getSlots().layout() : nothing());
            }

            void readLevels(std::vector<float>& levels)
            {
                static const size_t slotSize = slotFields().size();
                if (! streaming || levels.size() < kStripFields + slotSize * kNumSlots)
                    return;
                watch(processor.getSlots().layout());

                const auto vu = processor.getVuLevels();
                levels[0] = vu.db[0];
                levels[1] = vu.db[1];
                levels[2] = static_cast<float>(vu.numChannels);
                for (size_t slot = 0; slot < watched.size(); ++slot)
                    readSlot(watched[slot], levels.data() + kStripFields + slotSize * slot);
            }

            // 新しいフレームか ANALYZER_MODE の変化があったときだけ true。
            //  モードの変化でも送るのは、表示しなくなった側（Off なら両方）をスマホ側で消すため
            bool readSpectra(std::vector<uint8_t>& bytes)
            {
                std::array<SpectrumState, kNumSlots> now {};
                size_t numEqs = 0;
                for (const int unit : watched)
                    if (unit != kNoUnit && unitType(unit) == EffectType::eq)
                    {
                        const auto spectrum = processor.getUnit(unit).getSpectrum();
                        now[numEqs++] = { unit, spectrum.preGeneration, spectrum.postGeneration, analyzerMode(unit) };
                    }
                if (numEqs == 0 || now == lastSent)
                    return false;
                lastSent = now;

                bytes.assign(numEqs * kSpectrumBytes, 0);
                for (size_t i = 0; i < numEqs; ++i)
                {
                    const auto spectrum = processor.getUnit(now[i].unit).getSpectrum();
                    auto* out = bytes.data() + i * kSpectrumBytes;
                    if ((now[i].mode & 1) != 0)
                        std::transform(spectrum.pre, spectrum.pre + kSpectrumBins, out, jmremote::spectrumDbToByte);
                    if ((now[i].mode & 2) != 0)
                        std::transform(spectrum.post, spectrum.post + kSpectrumBins, out + kSpectrumBins, jmremote::spectrumDbToByte);
                }
                return true;
            }

        private:
            static constexpr size_t kStripFields = 3;

            struct SpectrumState
            {
                int unit = kNoUnit;
                juce::uint32 pre = 0, post = 0;
                int mode = 0; // 1 = Pre、2 = Post、3 = 両方
                bool operator==(const SpectrumState& other) const
                {
                    return unit == other.unit && pre == other.pre && post == other.post && mode == other.mode;
                }
            };

            static SlotLayout nothing()
            {
                SlotLayout layout {};
                layout.fill(kNoUnit);
                return layout;
            }

            int analyzerMode(int unit) const
            {
                return juce::roundToInt(
                    processor.getState().getRawParameterValue(unitIdPrefix(unit) + ze::id::ANALYZER_MODE.getParamID())->load());
            }

            void watch(const SlotLayout& next)
            {
                const auto contains = [](const SlotLayout& layout, int unit)
                { return std::find(layout.begin(), layout.end(), unit) != layout.end(); };
                for (const int unit : watched)
                    if (unit != kNoUnit && ! contains(next, unit))
                        processor.getUnit(unit).setViewed(Viewer::remote, false);
                for (const int unit : next)
                    if (unit != kNoUnit && ! contains(watched, unit))
                        processor.getUnit(unit).setViewed(Viewer::remote, true);
                watched = next;
            }

            void readSlot(int index, float* out)
            {
                *out++ = static_cast<float>(index);
                if (index == kNoUnit)
                    return; // 残りは 0 のまま
                auto& unit = processor.getUnit(index);
                const auto m = unit.getMeters();
                for (const float gain : { m.inPeakL, m.inPeakR, m.outPeakL, m.outPeakR, m.inRmsL, m.inRmsR, m.outRmsL, m.outRmsR })
                    *out++ = juce::Decibels::gainToDecibels(gain, unit.meterFloorDb());
                *out++ = m.inMomentary;
                *out++ = m.outMomentary;
                *out++ = unit.gainToReductionDb(m.minGain);
                *out++ = m.detectorDb;
                if (! unit.hasWaveform())
                    return;

                std::array<float, kWaveformSlicesPerFrame> peaks {}, gains {};
                const int count = unit.waveform.read(static_cast<int>(Viewer::remote), peaks.data(), gains.data(),
                                                     kWaveformSlicesPerFrame, true);
                *out++ = static_cast<float>(count);
                std::copy_n(peaks.begin(), count, out);
                for (int i = 0; i < count; ++i)
                    out[kWaveformSlicesPerFrame + i] = unit.gainToReductionDb(gains[static_cast<size_t>(i)]);
            }

            ZeroStripAudioProcessor& processor;
            bool streaming = false;
            SlotLayout watched = nothing();
            std::array<SpectrumState, kNumSlots> lastSent {};
        };

        // 0..4。範囲外や数でないものは nullopt（ハブも弾くが、ここでも確かめる）
        std::optional<int> slotArgument(const juce::var& args, const char* name)
        {
            const auto value = args.getProperty(name, {});
            if (! value.isInt() && ! value.isInt64() && ! value.isDouble())
                return std::nullopt;
            const int slot = static_cast<int>(value);
            return slot >= 0 && slot < kNumSlots ? std::make_optional(slot) : std::nullopt;
        }

        bool handleCommand(ZeroStripAudioProcessor& processor, const std::string& command, const juce::var& args)
        {
            auto& slots = processor.getSlots();
            if (command == "zerostrip.insertEffect")
            {
                static const juce::StringArray names { "gate", "comp", "eq", "limit" }; // EffectType の順
                const auto slot = slotArgument(args, "slot");
                const auto name = args.getProperty("effect", {}).toString();
                const int effect = names.indexOf(name);
                if (! slot || (effect < 0 && name != "empty"))
                    return false;
                // スマホで差しても、プラグイン画面で開いているスロットは変えない
                const int shown = slots.getActiveSlot();
                slots.insert(*slot, effect >= 0 ? std::make_optional(static_cast<EffectType>(effect)) : std::nullopt);
                slots.setActiveSlot(shown);
                return true;
            }
            if (command == "zerostrip.moveSlot")
            {
                const auto from = slotArgument(args, "from"), to = slotArgument(args, "to");
                if (! from || ! to)
                    return false;
                slots.move(*from, *to);
                return true;
            }
            const auto slot = slotArgument(args, "slot"); // zerostrip.resetEq
            const auto* unit = slot ? processor.getUnitInSlot(*slot) : nullptr;
            if (unit == nullptr || unit->type() != EffectType::eq)
                return false;
            slots.resetEqBands(unit->index());
            return true;
        }
    }

    jmremote::JuceRemoteSession::Product makeProduct(ZeroStripAudioProcessor& processor)
    {
        jmremote::JuceRemoteSession::Product product;
        product.pluginType = "zerostrip";
        product.pluginName = ZEROSTRIP_PRODUCT_NAME;
        product.pluginVersion = ZEROSTRIP_VERSION_STRING;
        for (const auto* parameter : processor.getParameters())
            if (const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(parameter))
                if (isExposed(withId->paramID))
                    product.exposedParamIds.push_back(withId->paramID.toStdString());
        product.meterLayout.levelFields = levelFields();
        product.meterLayout.spectrumBins = kSpectrumBins;

        const auto feed = std::make_shared<Feed>(processor);
        product.onMeterSubscription = [feed](bool streaming) { feed->setStreaming(streaming); };
        product.readMeters   = [feed](std::vector<float>& levels) { feed->readLevels(levels); };
        product.readSpectrum = [feed](std::vector<uint8_t>& bytes) { return feed->readSpectra(bytes); };
        product.commandHandler = [&processor](const std::string& command, const std::string& argsJson,
                                              std::string& outDataJson, std::string& outError)
        {
            const bool known = command == "zerostrip.insertEffect" || command == "zerostrip.moveSlot"
                               || command == "zerostrip.resetEq";
            if (! known || ! handleCommand(processor, command, juce::JSON::parse(juce::String::fromUTF8(argsJson.c_str()))))
            {
                outError = known ? "INVALID_PAYLOAD" : "COMMAND_FORBIDDEN";
                return false;
            }
            outDataJson = "{}";
            return true;
        };
        return product;
    }
}
