// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { webAudioEngine } from './WebAudioEngine';
import { insertEffect, moveSlot } from './WebParamState';

// Web デモでの bridge/juce.ts の代わり（vite.config.web.ts のエイリアス）。画面が使う分だけ。

const listeners = new Map<string, () => void>();
let nextListener = 1;

export const juceBridge = {
  whenReady: (callback: () => void): void => callback(),

  /** 窓の大きさ・キー入力の転送・スマホリモートは Web には無いので、null を返すだけ */
  callNative: async (name: string, ...args: unknown[]): Promise<unknown> => {
    if (name !== 'strip_action') return null;
    const [action, a, b] = args as [string, number, number];
    return action === 'insert' ? insertEffect(a, b) : moveSlot(a, b);
  },

  addEventListener: (event: string, callback: (data: unknown) => void): string => {
    const key = `${event}_${nextListener++}`;
    listeners.set(key, webAudioEngine.addEventListener(event, callback));
    return key;
  },

  removeEventListener: (key: string): void => {
    listeners.get(key)?.();
    listeners.delete(key);
  },
};

export async function openUrl(url: string): Promise<boolean> {
  window.open(url, '_blank', 'noopener');
  return true;
}
