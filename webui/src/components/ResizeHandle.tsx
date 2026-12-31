// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useRef, type PointerEventHandler } from 'react';
import { Box } from '@mui/material';
import { juceBridge } from '../bridge/juce';

// 右下のリサイズハンドル。
//  リサイズはバックプレッシャ方式で送る。host への resize は往復処理（callNative の Promise は
//  VST3 の onSize 完了で解決）で、完了を待たず高頻度に送ると要求が積み上がってウィンドウが
//  カーソルからどんどん遅れていく。「往復中は次を送らず、完了時に最新の保留サイズだけを送る」
//  ことで host が捌ける最大レートで常に最新サイズだけを届け、蓄積遅延を無くす。

interface Size {
  w: number;
  h: number;
}

const DOT = 'rgba(79, 195, 247, 1)';

export function ResizeHandle({ minWidth, minHeight }: { minWidth: number; minHeight: number }) {
  const dragging = useRef(false);
  const pending = useRef<Size | null>(null);
  const lastSent = useRef<Size | null>(null);
  const inFlight = useRef(false);
  // resizeBegin（CSS→論理 px 比率確定）の完了 Promise。最初の resizeTo はこれの解決を待つ（MixCompare 方式）。
  const beginReady = useRef<Promise<unknown> | null>(null);

  const pump = () => {
    if (inFlight.current) return;
    const next = pending.current;
    if (!next) return;
    pending.current = null;
    if (lastSent.current && lastSent.current.w === next.w && lastSent.current.h === next.h) return;
    lastSent.current = next;
    inFlight.current = true;
    let settled = false;
    const done = () => {
      if (settled) return;
      settled = true;
      inFlight.current = false;
      pump();
    };
    const safety = window.setTimeout(done, 200); // 完了応答が来なくてもフリーズしない安全策
    // 比率が確定する前に resizeTo が処理されて一度だけジャンプするのを防ぐ
    void (beginReady.current ?? Promise.resolve())
      .then(() => juceBridge.callNative('window_action', 'resizeTo', next.w, next.h))
      .then(() => {
        window.clearTimeout(safety);
        done();
      });
  };

  const onPointerDown: PointerEventHandler<HTMLDivElement> = (e) => {
    dragging.current = true;
    lastSent.current = { w: window.innerWidth, h: window.innerHeight };
    // ドラッグ開始時に CSS px → 論理 px の換算比率を native へ確定させる
    beginReady.current = juceBridge.callNative('window_action', 'resizeBegin', window.innerWidth, window.innerHeight);
    e.currentTarget.setPointerCapture(e.pointerId);
  };
  const onPointerMove: PointerEventHandler<HTMLDivElement> = (e) => {
    if (!dragging.current) return;
    // ハンドルの角をカーソル位置へ直接そろえる（掴んだ位置のズレを引きずらない）。左上端が (0,0) なので、
    //  clientX/clientY がそのまま目標サイズ（CSS px）になる。
    pending.current = {
      w: Math.round(Math.max(minWidth, e.clientX)),
      h: Math.round(Math.max(minHeight, e.clientY)),
    };
    pump();
  };
  const onPointerEnd: PointerEventHandler<HTMLDivElement> = (e) => {
    dragging.current = false;
    pump();
    if (e.currentTarget.hasPointerCapture?.(e.pointerId)) e.currentTarget.releasePointerCapture(e.pointerId);
  };

  return (
    <Box
      id='resizeHandle'
      onPointerDown={onPointerDown}
      onPointerMove={onPointerMove}
      onPointerUp={onPointerEnd}
      onPointerCancel={onPointerEnd}
      sx={{
        position: 'fixed',
        right: 0,
        bottom: 0,
        width: 24,
        height: 24,
        cursor: 'nwse-resize',
        touchAction: 'none',
        zIndex: 2147483647,
        backgroundColor: 'transparent',
        // 斜めに並ぶ 4 つの点（シリーズ共通の見た目）
        '&::after': {
          content: '""',
          position: 'absolute',
          right: 4,
          top: 8,
          width: 2,
          height: 2,
          background: DOT,
          borderRadius: '1px',
          pointerEvents: 'none',
          boxShadow: `-4px 4px 0 0 ${DOT}, -8px 8px 0 0 ${DOT}, -1px 7px 0 0 ${DOT}`,
        },
      }}
    />
  );
}
