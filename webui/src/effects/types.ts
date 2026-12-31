// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami

// plugin/src/effects/EffectTypes.h と揃える（SLOT_n の値の意味なので、並びを変えない）。
//  ユニット = エフェクト 1 台。番号は 種類 * 5 + 何台目か。SLOT_n の値はユニットの番号 + 1（0 = 空）。
export const SLOT_COUNT = 5;
const INSTANCES_PER_TYPE = SLOT_COUNT;

export const EFFECTS = [
  { name: 'Gate', idPrefix: 'GATE' },
  { name: 'Comp', idPrefix: 'COMP' },
  { name: 'EQ', idPrefix: 'EQ' },
  { name: 'Limit', idPrefix: 'LIMIT' },
] as const;

export type EffectType = 0 | 1 | 2 | 3;
/** strip_action の insert で「空にする」を表す種類 */
export const EMPTY = -1;

/** SLOT_n の値 → ユニットの番号（空は null） */
export const unitFromSlotValue = (value: number): number | null =>
  value >= 1 && value <= EFFECTS.length * INSTANCES_PER_TYPE ? value - 1 : null;

export const unitType = (unit: number): EffectType => Math.floor(unit / INSTANCES_PER_TYPE) as EffectType;

/** ホストのオートメーション一覧に出る名前の頭（"EQ 2" など） */
export const unitName = (unit: number): string => `${EFFECTS[unitType(unit)].name} ${(unit % INSTANCES_PER_TYPE) + 1}`;

/** パラメータ ID の頭（"GATE2_" など） */
export const unitIdPrefix = (unit: number): string =>
  `${EFFECTS[unitType(unit)].idPrefix}${(unit % INSTANCES_PER_TYPE) + 1}_`;
