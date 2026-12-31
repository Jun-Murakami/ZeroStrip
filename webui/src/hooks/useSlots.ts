// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useState } from 'react';
import { juceBridge } from '../bridge/juce';
import { EMPTY, unitFromSlotValue, type EffectType } from '../effects/types';
import { useJuceComboBoxIndex } from './useJuceParam';

// native から値が届くまでの間の並び（既定: Gate → Comp → EQ → Limit → 空）
const DEFAULT_VALUES = [1, 6, 11, 16, 0];

/** 並べ替えの直後だけの、画面が先に出しておく並び */
interface Expected {
  values: number[];
  active: number;
}

/**
 * 5 つのスロットの中身・開いているスロットと、その操作。
 *  並びを決めるのは native（plugin/src/SlotEditor）で、画面は SLOT_n と ACTIVE_SLOT を映す。
 *  ただし並べ替えだけは、離した瞬間に新しい並びを出しておく（native の返事を待つ間、タブが元の位置へ
 *  戻って見えるため）。返事が届いた時点で SLOT_n も変わっているので、そこで元の映し方に戻す。
 */
export function useSlots() {
  const slot1 = useJuceComboBoxIndex('SLOT_1', DEFAULT_VALUES[0]).index;
  const slot2 = useJuceComboBoxIndex('SLOT_2', DEFAULT_VALUES[1]).index;
  const slot3 = useJuceComboBoxIndex('SLOT_3', DEFAULT_VALUES[2]).index;
  const slot4 = useJuceComboBoxIndex('SLOT_4', DEFAULT_VALUES[3]).index;
  const slot5 = useJuceComboBoxIndex('SLOT_5', DEFAULT_VALUES[4]).index;
  const { index: activeSlot, setIndex: select } = useJuceComboBoxIndex('ACTIVE_SLOT');
  const [expected, setExpected] = useState<Expected | null>(null);

  const values = expected?.values ?? [slot1, slot2, slot3, slot4, slot5];
  const active = expected?.active ?? activeSlot;

  // 同じユニットが 2 つのスロットに入っていたら、後ろの方は空とみなす（native の withoutDuplicates と同じ）
  const units = values.map((value, i) => (values.indexOf(value) === i ? unitFromSlotValue(value) : null));

  const insert = (slot: number, type: EffectType | null) => {
    void juceBridge.callNative('strip_action', 'insert', slot, type ?? EMPTY);
    select(slot);
  };

  const move = (from: number, to: number) => {
    if (from === to) return;
    const order = [0, 1, 2, 3, 4];
    order.splice(to, 0, ...order.splice(from, 1));
    const next: Expected = { values: order.map((i) => values[i]), active: order.indexOf(active) };
    setExpected(next);
    void juceBridge
      .callNative('strip_action', 'move', from, to)
      // 返事を待つ間に次の並べ替えをしていたら、そちらの並びを残す
      .then(() => setExpected((current) => (current === next ? null : current)));
  };

  return { units, active, select, insert, move };
}
