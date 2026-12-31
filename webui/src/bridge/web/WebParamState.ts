// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { SLOT_COUNT, unitFromSlotValue, unitIdPrefix, unitType } from '../../effects/types';
// パラメータの ID・範囲・既定値の一覧。プラグインと違っていればプラグインのテストが落ちるので、写しを持たずに読む
import table from '../../../../tests/parameters.txt?raw';
import { webAudioEngine } from './WebAudioEngine';

// Web デモのパラメータ。プラグインでは APVTS が持つ値を、ここが持つ。
//  @juce-framework/webview の SliderState / ToggleState / ComboBoxState と、画面が使う分だけ同じ形にしてある。

type Listener = () => void;

/** 値は正規化していないもの（dB、ms、選択肢の番号、0 / 1）。変わったら、画面と音声処理の両方へ知らせる */
class Parameter {
  private listeners = new Map<number, Listener>();
  private nextListener = 1;
  readonly id: string;
  readonly initial: number;
  value: number;

  readonly valueChangedEvent = {
    addListener: (listener: Listener): number => {
      this.listeners.set(this.nextListener, listener);
      return this.nextListener++;
    },
    removeListener: (handle: number): void => {
      this.listeners.delete(handle);
    },
    // 画面の hook は、値を入れた後に自分でもこれを呼ぶ
    callListeners: (): void => this.listeners.forEach((listener) => listener()),
  };

  constructor(id: string, initial: number) {
    this.id = id;
    this.initial = initial;
    this.value = initial;
    webAudioEngine.setParam(id, initial);
  }

  set(value: number): void {
    if (value === this.value) return;
    this.value = value;
    webAudioEngine.setParam(this.id, value);
    this.valueChangedEvent.callListeners();
  }
}

class WebSliderState extends Parameter {
  private readonly min: number;
  private readonly max: number;

  constructor(id: string, initial: number, min: number, max: number) {
    super(id, initial);
    this.min = min;
    this.max = max;
  }

  // 対数のつまみでも線形でよい（部品の側が、線形に読み替えてから渡してくる。プラグインでも同じ）
  setNormalisedValue = (normalised: number): void =>
    this.set(this.min + Math.max(0, Math.min(1, normalised)) * (this.max - this.min));
  getNormalisedValue = (): number => (this.value - this.min) / (this.max - this.min);
  getScaledValue = (): number => this.value;
  sliderDragStarted = (): void => {};
  sliderDragEnded = (): void => {};
}

class WebToggleState extends Parameter {
  getValue = (): boolean => this.value >= 0.5;
  setValue = (value: boolean): void => this.set(value ? 1 : 0);
}

class WebComboBoxState extends Parameter {
  private readonly count: number;

  constructor(id: string, initial: number, count: number) {
    super(id, initial);
    this.count = count;
  }

  getChoiceIndex = (): number => this.value;
  setChoiceIndex = (index: number): void => this.set(Math.max(0, Math.min(this.count - 1, Math.round(index))));
}

export const sliders = new Map<string, WebSliderState>();
export const toggles = new Map<string, WebToggleState>();
export const comboBoxes = new Map<string, WebComboBoxState>();

// 1 行 = ID | 名前 | 単位 | default 値 | 0..1: 0 / 0.25 / 0.5 / 0.75 / 1 での値 | オートメーション | 選択肢
for (const line of table.split(/\r?\n/)) {
  if (line === '') continue;
  const [id, , , defaultText, curveText, , choices] = line.split(' | ').map((part) => part.trim());
  const initial = Number(defaultText.replace('default', ''));
  const curve = curveText.replace('0..1:', '').trim();
  const points = curve.split(' ').map(Number);
  if (choices) comboBoxes.set(id, new WebComboBoxState(id, initial, choices.split(', ').length));
  else if (curve === '0 0 1 1 1') toggles.set(id, new WebToggleState(id, initial));
  else sliders.set(id, new WebSliderState(id, initial, points[0], points[points.length - 1]));
}

// ---- スロットの操作。plugin/src/SlotEditor.cpp と同じ動きにする ------------------------------

const slots = Array.from({ length: SLOT_COUNT }, (_, i) => comboBoxes.get(`SLOT_${i + 1}`)!);
const activeSlot = comboBoxes.get('ACTIVE_SLOT')!;

const layout = (): number[] => {
  const values = slots.map((slot) => slot.value);
  // 同じユニットが 2 つのスロットにあれば、後ろの方は空とみなす
  return values.map((value, i) => (values.indexOf(value) === i ? value : 0));
};
const setLayout = (values: number[]): void => values.forEach((value, i) => slots[i].set(value));

/** エフェクトを差す。使っていないうちでいちばん若い番号の台を、既定値に戻して使う。種類が範囲外なら空にする */
export function insertEffect(slot: number, effect: number): number[] {
  const values = layout();
  let value = 0;
  if (effect >= 0) {
    const before = unitFromSlotValue(values[slot]);
    if (before !== null && unitType(before) === effect) {
      activeSlot.set(slot);
      return values;
    }
    value = effect * SLOT_COUNT + 1;
    while (values.includes(value)) ++value;
    const prefix = unitIdPrefix(value - 1);
    for (const group of [sliders, toggles, comboBoxes])
      for (const parameter of group.values()) if (parameter.id.startsWith(prefix)) parameter.set(parameter.initial);
  }
  values[slot] = value;
  setLayout(values);
  activeSlot.set(slot);
  return values;
}

/** 並べ替える。開いているスロットは、中身と一緒に動く */
export function moveSlot(from: number, to: number): number[] {
  const values = layout();
  const order = values.map((_, i) => i);
  values.splice(to, 0, ...values.splice(from, 1));
  order.splice(to, 0, ...order.splice(from, 1));
  setLayout(values);
  activeSlot.set(order.indexOf(activeSlot.value));
  return values;
}
