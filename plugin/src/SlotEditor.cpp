// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "SlotEditor.h"

#include "ParameterIDs.h"
#include "effects/eq/ParameterIDs.h"

#include <algorithm>
#include <cmath>

namespace zs
{
    namespace
    {
        bool isSlot(int slot) noexcept { return slot >= 0 && slot < kNumSlots; }
    }

    SlotEditor::SlotEditor(juce::AudioProcessorValueTreeState& newState)
        : state(newState), activeSlot(*newState.getRawParameterValue(id::ACTIVE_SLOT.getParamID()))
    {
        for (int i = 0; i < kNumSlots; ++i)
            slots[static_cast<size_t>(i)] = state.getRawParameterValue(id::slot(i).getParamID());
    }

    SlotLayout SlotEditor::layout() const noexcept
    {
        SlotLayout result {};
        for (size_t i = 0; i < result.size(); ++i)
            result[i] = unitFromSlotValue(static_cast<int>(slots[i]->load() + 0.5f));
        return withoutDuplicates(result);
    }

    int SlotEditor::getActiveSlot() const noexcept
    {
        return juce::jlimit(0, kNumSlots - 1, static_cast<int>(activeSlot.load() + 0.5f));
    }

    void SlotEditor::setNormalised(juce::RangedAudioParameter& parameter, float value)
    {
        if (std::abs(parameter.getValue() - value) < 1.0e-6f)
            return;
        parameter.beginChangeGesture();
        parameter.setValueNotifyingHost(value);
        parameter.endChangeGesture();
    }

    void SlotEditor::setSlot(int slot, int unit)
    {
        auto& parameter = *state.getParameter(id::slot(slot).getParamID());
        setNormalised(parameter, parameter.convertTo0to1(static_cast<float>(slotValueFromUnit(unit))));
    }

    void SlotEditor::setActiveSlot(int slot)
    {
        if (! isSlot(slot))
            return;
        auto& parameter = *state.getParameter(id::ACTIVE_SLOT.getParamID());
        setNormalised(parameter, parameter.convertTo0to1(static_cast<float>(slot)));
    }

    void SlotEditor::resetUnit(int unit)
    {
        const auto prefix = unitIdPrefix(unit);
        for (auto* parameter : state.processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged != nullptr && ranged->paramID.startsWith(prefix))
                setNormalised(*ranged, ranged->getDefaultValue());
    }

    void SlotEditor::insert(int slot, std::optional<EffectType> effect)
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        if (! isSlot(slot))
            return;

        const ScopedEdit edit(*this);
        auto current = layout();
        const int before = current[static_cast<size_t>(slot)];
        int unit = kNoUnit;
        if (effect.has_value())
        {
            if (before != kNoUnit && unitType(before) == *effect)
            {
                setActiveSlot(slot);
                return;
            }
            // 使っていないもののうち、いちばん若い番号。同時に差せるのは 5 台までなので、必ず 1 台は空いている
            for (int instance = 0; unit == kNoUnit && instance < kInstancesPerType; ++instance)
                if (const int candidate = unitIndex(*effect, instance);
                    std::find(current.begin(), current.end(), candidate) == current.end())
                    unit = candidate;
            jassert(unit != kNoUnit);
            resetUnit(unit);
        }
        current[static_cast<size_t>(slot)] = unit;
        for (int i = 0; i < kNumSlots; ++i)
            setSlot(i, current[static_cast<size_t>(i)]);
        setActiveSlot(slot);
    }

    void SlotEditor::move(int from, int to)
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        if (! isSlot(from) || ! isSlot(to) || from == to)
            return;

        const ScopedEdit edit(*this);
        auto current = layout();
        std::array<int, kNumSlots> origin { 0, 1, 2, 3, 4 };
        const auto shift = [from, to](auto& items)
        {
            if (from < to)
                std::rotate(items.begin() + from, items.begin() + from + 1, items.begin() + to + 1);
            else
                std::rotate(items.begin() + to, items.begin() + from, items.begin() + from + 1);
        };
        shift(current);
        shift(origin);
        for (int i = 0; i < kNumSlots; ++i)
            setSlot(i, current[static_cast<size_t>(i)]);

        const auto active = std::find(origin.begin(), origin.end(), getActiveSlot());
        setActiveSlot(static_cast<int>(active - origin.begin()));
    }

    void SlotEditor::resetEqBands(int unit)
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        if (unit < 0 || unit >= kNumUnits || unitType(unit) != EffectType::eq)
            return;
        const auto prefix = unitIdPrefix(unit);
        for (int i = 0; i < ze::id::kNumBands; ++i)
            for (const auto& id : { ze::id::bandOnID(i), ze::id::bandFreqID(i), ze::id::bandGainID(i), ze::id::bandQID(i),
                                    ze::id::bandSlopeID(i) })
                if (auto* parameter = state.getParameter(prefix + id))
                    setNormalised(*parameter, parameter->getDefaultValue());
    }
} // namespace zs
