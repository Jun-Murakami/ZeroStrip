// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { juceBridge as nativeBridge } from '../bridge/juce';

// 表示中のユニットのイベント（meterUpdate / waveformUpdate / spectrumUpdate）だけを渡す juceBridge。
//  native が送るのも表示中のユニットの分だけだが、タブを替えた直後には、替える前のユニットの分がまだ届く。
//  それを新しい画面のメーターに混ぜないため、イベントに付いている unit で見分ける。
let shownUnit = -1;

export function setShownUnit(unit: number): void {
  shownUnit = unit;
}

export const juceBridge = {
  addEventListener: (event: string, callback: (data: unknown) => void): string =>
    nativeBridge.addEventListener(event, (data) => {
      if ((data as { unit?: number } | null)?.unit === shownUnit) callback(data);
    }),
  removeEventListener: (key: string): void => nativeBridge.removeEventListener(key),
};
