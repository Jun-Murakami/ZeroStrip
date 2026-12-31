// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { comboBoxes, sliders, toggles } from './WebParamState';

// Web デモでの @juce-framework/webview の代わり（vite.config.web.ts のエイリアス）。

export const getSliderState = (id: string) => sliders.get(id) ?? null;
export const getToggleState = (id: string) => toggles.get(id) ?? null;
export const getComboBoxState = (id: string) => comboBoxes.get(id) ?? null;
