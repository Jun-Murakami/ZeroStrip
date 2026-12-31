// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { createContext, useContext, useMemo } from 'react';
import { getComboBoxState, getSliderState, getToggleState } from '@juce-framework/webview';

// 表示中のユニットのパラメータ ID の頭（"GATE2_" など）。
//  各エフェクトの画面は元製品の部品をそのまま使うので、部品は元の ID（"THRESHOLD"）で読み書きする。
//  このスコープの中では、それが表示中のユニットのパラメータ（"GATE2_THRESHOLD"）になる。
export const ParamScope = createContext('');

export function useScopedSliderState(id: string): ReturnType<typeof getSliderState> | null {
  const prefix = useContext(ParamScope);
  return useMemo(() => getSliderState(prefix + id) ?? null, [prefix, id]);
}

export function useScopedToggleState(id: string): ReturnType<typeof getToggleState> | null {
  const prefix = useContext(ParamScope);
  return useMemo(() => getToggleState(prefix + id) ?? null, [prefix, id]);
}

export function useScopedComboBoxState(id: string): ReturnType<typeof getComboBoxState> | null {
  const prefix = useContext(ParamScope);
  return useMemo(() => getComboBoxState(prefix + id) ?? null, [prefix, id]);
}
