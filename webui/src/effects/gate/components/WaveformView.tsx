// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import React, { useEffect, useLayoutEffect, useRef } from 'react';
import { Box, Typography } from '@mui/material';
import { juceBridge } from '../../unitBridge';
import { useJuceSliderValue } from '../hooks/useJuceParam';
import { CANVAS_LAYER_STYLE, canvasDpr, crisp, fitCanvas } from './hiDpiCanvas';

// ============================================================================
// WaveformView
// ============================================================================
//  Pro-C / Pro-L 風のオシロスコープ表示。
//  - 右端が now、左に向かって過去へ流れる（右→左スクロール、約 7 秒ぶん）。
//  - 位相はマージ済みの絶対値（|L|,|R| の max）。
//  - 縦軸は 0 dB (top) ... -80 dB (bottom) の線形スケール。THRESHOLD フェーダーと同じなので、
//    つまみの高さと Threshold 線の高さが揃う。
//  - 処理後（ピーク - GR）のエンベロープをシアンのグラデーションで塗る。
//  - 処理が掛かった所だけ、処理前（入力のピーク）をその背景にグレーで描く。グレーで見えるのは
//    下げられて消えた分で、処理が掛かっていない所にグレーは出ない。
//  - Threshold 値に応じて水平線を描く。
//  - GR は塗らずにオレンジの線で描く。Threshold の水平線を起点（GR 0 dB）に、下へ伸びる。
//    ゲートが実際に掛けたゲインの slice 最小値から dB 換算した値で、GR が無い所では線を切る。
//
// データは `waveformUpdate` イベント経由で slice 単位の配列を受け取り、
//  内部のリングバッファ（ref）に書き込む。React state は使わず、rAF で canvas を
//  直接描き直して再レンダーを回避する。
//
// キャンバスを 4 枚重ね、それぞれ変わったときだけ描き直す（下から順に）。
//  - base: 背景・dB グリッド。サイズ（と解像度）が変わったときだけ。
//  - wave: 処理前のグレー・処理後のシアン・GR の線。slice が届いたフレームと、Threshold・サイズが
//    変わったとき。勾配は描き直しのたびには作らない。表示中の slice がすべて平坦（無音・GR なし）のまま変わらない
//    ときは描き直さない。
//  - labels: 右端内側の dB 目盛りラベル（影付き文字で重い）。サイズ（と解像度）が変わったときだけ。
//  - line: Threshold 水平線。Threshold・サイズが変わったときだけ。

const MIN_DB = -80;

const dbToUnit = (db: number): number => (Math.max(MIN_DB, Math.min(0, db)) - MIN_DB) / (0 - MIN_DB);
const dbToY = (db: number, h: number): number => h - dbToUnit(db) * h;

// リニア振幅 → dB（min クランプ）
const linToDb = (lin: number): number => {
  if (lin <= 1e-6) return MIN_DB;
  return 20 * Math.log10(lin);
};

// 描画ループで参照する定数は module-level に置いて毎フレームのアロケーションを避ける。
//  THRESHOLD フェーダーの目盛りと同じ値。
const DB_GRID_LEVELS: readonly number[] = [-12, -24, -40, -60];
const DB_SCALE_MARKS: ReadonlyArray<readonly [number, string]> = [
  [  0,   '0'],
  [-12, '-12'],
  [-24, '-24'],
  [-40, '-40'],
  [-60, '-60'],
  [-80, '-80'],
];

// waveformUpdate の生データ型
interface WaveformUpdateData {
  sliceHz?: number;
  peaks?: number[];  // linear amplitude per slice
  grDb?: number[];   // gain reduction in dB per slice (>= 0)
}

interface WaveformViewProps {
  width: number;
  height: number;
  seconds?: number;           // 表示秒数（既定 7）
  sliceHz?: number;           // スライスレート（既定 200）
  isResizing?: boolean;       // ウィンドウリサイズ中は描画をスキップ（負荷軽減）
}

// 表示用リングバッファ（slice 単位）。
//  ピークは届いた時点で縦位置の比率（0..1、サイズに依らない）にしておき、毎フレームの log10 を省く。
interface WaveRing {
  /** 処理前（入力のピーク） */
  peakUnit: Float64Array;
  /** 処理後（ピーク - GR） */
  passedUnit: Float64Array;
  grDb: Float32Array;
  writeIdx: number;
  /** 平坦でない slice の数。0 なら wave レイヤには何も見えない。 */
  active: number;
}

/** これ以下の GR は「処理なし」とみなす。 */
const GR_EPSILON_DB = 0.01;

const createRing = (len: number): WaveRing => ({
  peakUnit: new Float64Array(len),
  passedUnit: new Float64Array(len),
  grDb: new Float32Array(len),
  writeIdx: 0,
  active: 0,
});

// 平坦な slice: ピークが表示下限以下（画面底）で GR も無い。塗りの面積が無く何も見えない。
const isFlatSlice = (peakUnit: number, grDb: number): boolean => peakUnit === 0 && grDb <= GR_EPSILON_DB;

/** slice を書き込む。描き直しが要るか（平坦なまま変わらないなら false）を返す。 */
const pushSlices = (ring: WaveRing, ps: readonly number[], gs: readonly number[], n: number): boolean => {
  const activeBefore = ring.active;
  const len = ring.peakUnit.length;
  let w = ring.writeIdx;
  for (let i = 0; i < n; ++i) {
    if (!isFlatSlice(ring.peakUnit[w], ring.grDb[w])) ring.active--;
    const peakDb = linToDb(ps[i]);
    ring.peakUnit[w] = dbToUnit(peakDb);
    ring.passedUnit[w] = dbToUnit(peakDb - gs[i]);
    ring.grDb[w] = gs[i];
    if (!isFlatSlice(ring.peakUnit[w], ring.grDb[w])) ring.active++;
    w = (w + 1) % len;
  }
  ring.writeIdx = w;
  return activeBefore > 0 || ring.active > 0;
};

// 処理後のシアン: 上端はテーマプライマリの α=1.0、下へ向かって暗く沈める。
//  ゲートの処理後は小さい音ほど底の近くに来るので、底でも見える明るさを残す。
const PASSED_STOPS: ReadonlyArray<readonly [number, string]> = [
  [0.00, 'rgba(79,195,247,1.00)'],
  [0.35, 'rgba(79,195,247,0.85)'],
  [0.70, 'rgba(79,195,247,0.55)'],
  [1.00, 'rgba(79,195,247,0.25)'],
];
// 処理前のグレー: シアンと混ざらない単色。
const INPUT_COLOUR = '#5c5c5c';
// GR の線: GR メーターと同じオレンジ。
const GR_COLOUR = '#ffab00';
const GR_LINE_WIDTH = 1.5;

// ---- base: 背景 + dB グリッド ----
const drawBase = (ctx: CanvasRenderingContext2D, cssW: number, cssH: number, dpr: number) => {
  // 背景は不透明で全面を塗るので、前回の描画の消去は不要。
  ctx.fillStyle = '#1a1a1a';
  ctx.fillRect(0, 0, cssW, cssH);

  ctx.strokeStyle = 'rgba(255,255,255,0.08)';
  ctx.lineWidth = 1;
  for (const db of DB_GRID_LEVELS) {
    const y = crisp(dbToY(db, cssH), dpr);
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(cssW, y);
    ctx.stroke();
  }
};

// ---- labels: 右端内側 dB 目盛りラベル ----
const drawLabels = (ctx: CanvasRenderingContext2D, cssW: number, cssH: number) => {
  ctx.clearRect(0, 0, cssW, cssH);
  ctx.save();
  ctx.font = '9px sans-serif';
  ctx.textAlign = 'right';
  ctx.textBaseline = 'middle';
  ctx.lineJoin = 'round';
  ctx.lineWidth = 2.5;
  ctx.strokeStyle = 'rgba(37, 37, 37, 0.5)';
  ctx.fillStyle = 'rgba(255, 255, 255, 1)';
  ctx.shadowColor  = 'rgba(37, 37, 37, 0.75)';
  ctx.shadowBlur   = 3;
  ctx.shadowOffsetX = 0;
  ctx.shadowOffsetY = 1;
  for (const [db, label] of DB_SCALE_MARKS) {
    let y = dbToY(db, cssH);
    const padY = 6;
    y = Math.max(padY, Math.min(cssH - padY, y));
    ctx.strokeText(label, cssW - 3, y);
    const prevShadow = ctx.shadowColor;
    ctx.shadowColor = 'rgba(0, 0, 0, 0)';
    ctx.fillText(label, cssW - 3, y);
    ctx.shadowColor = prevShadow;
  }
  ctx.restore();
};

// ---- line: Threshold 水平線（dashed, white）----
//  下端（OFF）のときは引かない。
const drawThresholdLine = (ctx: CanvasRenderingContext2D, cssW: number, cssH: number, dpr: number, threshold: number) => {
  ctx.clearRect(0, 0, cssW, cssH);
  if (threshold > MIN_DB) {
    const yThreshold = dbToY(threshold, cssH);
    ctx.strokeStyle = 'rgba(255, 255, 255, 0.9)';
    ctx.lineWidth = 1;
    ctx.setLineDash([4, 3]);
    const y = crisp(yThreshold, dpr);
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(cssW, y);
    ctx.stroke();
    ctx.setLineDash([]);
  }
};

// base / labels（サイズと解像度だけで決まるレイヤ）を描く。
const paintStaticLayers = (
  baseCanvas: HTMLCanvasElement | null,
  labelsCanvas: HTMLCanvasElement | null,
  cssW: number,
  cssH: number,
  dpr: number,
) => {
  const base = fitCanvas(baseCanvas, cssW, cssH, dpr);
  if (base) drawBase(base, cssW, cssH, dpr);
  const labels = fitCanvas(labelsCanvas, cssW, cssH, dpr);
  if (labels) drawLabels(labels, cssW, cssH);
};

/** wave レイヤの勾配（サイズごとに 1 度だけ作る）。 */
interface WaveGradients {
  passed: CanvasGradient | null;
}

// 処理後のエンベロープ（底まで塗る）。
const passedPath = (ring: WaveRing, cssW: number, cssH: number): Path2D => {
  const { passedUnit, writeIdx } = ring;
  const len = passedUnit.length;
  const path = new Path2D();
  path.moveTo(0, cssH);
  for (let i = 0; i < len; ++i) {
    path.lineTo((i * cssW) / len, cssH - passedUnit[(writeIdx + i) % len] * cssH);
  }
  path.lineTo(cssW, cssH);
  path.closePath();
  return path;
};

// 処理前と処理後に挟まれた帯。処理が掛かった区間ごとに閉じた形にする（掛かっていない所には何も無い）。
//  シアンの下には敷かない: 半透明のシアンにグレーが透けると濁って見える。
const reducedPath = (ring: WaveRing, cssW: number, cssH: number): Path2D => {
  const { peakUnit, passedUnit, grDb, writeIdx } = ring;
  const len = peakUnit.length;
  const xOf = (i: number) => (i * cssW) / len;
  const path = new Path2D();
  let i = 0;
  while (i < len) {
    if (grDb[(writeIdx + i) % len] <= GR_EPSILON_DB) {
      i++;
      continue;
    }
    let end = i;
    while (end < len && grDb[(writeIdx + end) % len] > GR_EPSILON_DB) end++;
    // 隣の「処理なし」の slice（処理前 = 処理後）まで含めて、シアンの縁と隙間なくつなぐ。
    const from = Math.max(0, i - 1);
    const to = Math.min(len - 1, end);
    path.moveTo(xOf(from), cssH - peakUnit[(writeIdx + from) % len] * cssH);
    for (let k = from + 1; k <= to; ++k) path.lineTo(xOf(k), cssH - peakUnit[(writeIdx + k) % len] * cssH);
    for (let k = to; k >= from; --k) path.lineTo(xOf(k), cssH - passedUnit[(writeIdx + k) % len] * cssH);
    path.closePath();
    i = end;
  }
  return path;
};

// GR の線。Threshold の線から下へ。GR が無い所では切り、立ち上がりと戻りは Threshold の線とつなぐ。
//  同じ値が続く間（閉じたままのゲート）は点を増やさない。
const reductionPath = (ring: WaveRing, cssW: number, cssH: number, threshold: number): Path2D => {
  const { grDb, writeIdx } = ring;
  const len = grDb.length;
  // 目盛りの下限より下へ出る線が枠の外に隠れないように、線の太さの分だけ内側で止める。
  const maxY = cssH - GR_LINE_WIDTH / 2;
  const originY = Math.min(maxY, dbToY(threshold, cssH));
  const path = new Path2D();
  let drawing = false;
  let lastX = 0;
  let lastY = 0;
  let held = false;
  for (let i = 0; i < len; ++i) {
    const gr = grDb[(writeIdx + i) % len];
    const x = (i * cssW) / len;
    if (gr <= GR_EPSILON_DB) {
      if (drawing) {
        if (held) path.lineTo(lastX, lastY);
        path.lineTo(x, originY);
      }
      drawing = false;
      held = false;
      continue;
    }
    const y = Math.min(maxY, dbToY(threshold - gr, cssH));
    if (!drawing) {
      if (i === 0) path.moveTo(x, y);
      else {
        path.moveTo(((i - 1) * cssW) / len, originY);
        path.lineTo(x, y);
      }
      drawing = true;
    } else if (y === lastY) {
      held = true;
    } else {
      if (held) path.lineTo(lastX, lastY);
      path.lineTo(x, y);
      held = false;
    }
    lastX = x;
    lastY = y;
  }
  if (drawing) path.lineTo(cssW, lastY);
  return path;
};

// ---- wave: 処理前のグレー → 処理後のシアン → GR のオレンジの線 ----
const drawWave = (
  ctx: CanvasRenderingContext2D,
  cssW: number,
  cssH: number,
  threshold: number,
  ring: WaveRing,
  grads: WaveGradients,
) => {
  ctx.clearRect(0, 0, cssW, cssH);
  // すべて平坦なら描くものが無い。
  if (ring.active === 0) return;

  ctx.fillStyle = INPUT_COLOUR;
  ctx.fill(reducedPath(ring, cssW, cssH));

  if (!grads.passed) {
    const g = ctx.createLinearGradient(0, 0, 0, cssH);
    for (const [stop, colour] of PASSED_STOPS) g.addColorStop(stop, colour);
    grads.passed = g;
  }
  ctx.fillStyle = grads.passed;
  ctx.fill(passedPath(ring, cssW, cssH));

  ctx.strokeStyle = GR_COLOUR;
  ctx.lineWidth = GR_LINE_WIDTH;
  ctx.lineJoin = 'bevel';
  ctx.stroke(reductionPath(ring, cssW, cssH, threshold));
};

export const WaveformView: React.FC<WaveformViewProps> = ({
  width,
  height,
  seconds = 7,
  sliceHz = 200,
  isResizing = false,
}) => {
  // Threshold をここで購読。App.tsx は購読しないことで Threshold ドラッグ中の
  //  App 全体の再レンダーを避ける（ZeroLimit の Link と同じ方針）。
  const { value: thresholdDb } = useJuceSliderValue('THRESHOLD');
  const baseRef = useRef<HTMLCanvasElement>(null);
  const waveRef = useRef<HTMLCanvasElement>(null);
  const labelsRef = useRef<HTMLCanvasElement>(null);
  const lineRef = useRef<HTMLCanvasElement>(null);

  // 表示用リングバッファ（slice 単位）。サイズはスライスレート × 秒数。
  //  render 中の ref アクセス（react-hooks/refs）を避けるため確保は layout effect 内で行い、
  //  bufferLen が変わった時だけ再確保する（旧 lazy-init と同じく確保は最小回数）。
  const bufferLen = Math.max(16, Math.round(sliceHz * seconds));
  const ringRef = useRef<WaveRing | null>(null);

  useLayoutEffect(() => {
    if (!ringRef.current || ringRef.current.peakUnit.length !== bufferLen) {
      ringRef.current = createRing(bufferLen);
    }
  }, [bufferLen]);

  // base / labels を描いたときの解像度（解像度が変わったら wave の描き直しのついでに描き直す）。
  const staticDprRef = useRef(0);

  // base / labels: サイズが変わったときだけ。
  //  リサイズ中は canvas bitmap 再確保 + 描画をスキップ（枠の CSS サイズだけ追従し、キャンバスは伸び縮みする）。
  useLayoutEffect(() => {
    if (isResizing) return;
    const dpr = canvasDpr();
    paintStaticLayers(baseRef.current, labelsRef.current, width, height, dpr);
    staticDprRef.current = dpr;
  }, [width, height, isResizing]);

  // wave / line を描く関数（rAF から最新のものを呼ぶ）。リサイズ中は何もしない。
  const paintWaveRef = useRef<() => void>(() => {});
  const rafRef = useRef<number | null>(null);

  // wave / line: サイズ・Threshold が変わったとき（以後 slice が届いたフレームは wave だけ）。
  useLayoutEffect(() => {
    if (isResizing) {
      paintWaveRef.current = () => {};
      return;
    }
    const grads: WaveGradients = { passed: null };
    let lineDpr = 0;
    const paint = () => {
      const dpr = canvasDpr();
      if (dpr !== staticDprRef.current) {
        paintStaticLayers(baseRef.current, labelsRef.current, width, height, dpr);
        staticDprRef.current = dpr;
      }
      if (dpr !== lineDpr) {
        const line = fitCanvas(lineRef.current, width, height, dpr);
        if (line) drawThresholdLine(line, width, height, dpr, thresholdDb);
        lineDpr = dpr;
      }
      const ring = ringRef.current;
      const wave = fitCanvas(waveRef.current, width, height, dpr);
      if (wave && ring) drawWave(wave, width, height, thresholdDb, ring, grads);
    };
    paintWaveRef.current = paint;
    paint();
  }, [width, height, isResizing, thresholdDb]);

  // waveformUpdate 購読。ring buffer に書き込み、次の rAF で wave レイヤを描き直す。
  //  イベント配信元 (C++ 側 60Hz タイマ) が描画トリガーを兼ねる。
  //
  //  60Hz 化のちらつき対策: 新しい slice が無い / ペイロードが空のイベントが届いた場合は
  //  早期 return で redraw を走らせない。canvas 画素は前フレームのまま残るので、
  //  "描画データが落ちた場合は前のフレームを保持" という挙動になる。
  //  C++ 側も available == 0 のときは emit しないので、通常この分岐には落ちない想定。
  useEffect(() => {
    const id = juceBridge.addEventListener('waveformUpdate', (d: unknown) => {
      const wf = d as WaveformUpdateData;
      const ps = wf.peaks;
      const gs = wf.grDb;
      if (!ps || !gs) return;
      const n = Math.min(ps.length, gs.length);
      if (n === 0) return;  // 前フレーム保持

      const ring = ringRef.current;
      if (!ring) return;
      if (!pushSlices(ring, ps, gs, n)) return;  // 平坦なまま（無音）なら描き直さない
      if (rafRef.current === null) {
        rafRef.current = requestAnimationFrame(() => {
          rafRef.current = null;
          paintWaveRef.current();
        });
      }
    });
    return () => {
      juceBridge.removeEventListener(id);
      if (rafRef.current !== null) cancelAnimationFrame(rafRef.current);
      rafRef.current = null;
    };
  }, []);

  return (
    <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
      {/* 36px ヘッダ — ParameterFader / RatioGraph / VUMeter と同じ高さに合わせて
           canvas の上端を他の slider / メーターバーの上端と垂直にアラインさせる。 */}
      <Box sx={{ height: 36, display: 'flex', alignItems: 'flex-end', justifyContent: 'center', pb: 0.25 }}>
        <Typography variant='caption' sx={{ fontSize: '9px', color: 'text.secondary', fontWeight: 500, lineHeight: 1 }}>
          WAVEFORM
        </Typography>
      </Box>
      {/* 4 枚のキャンバスを重ねる枠。枠線・角丸・サイズは以前の 1 枚のキャンバスと同じ。 */}
      <div
        style={{
          position: 'relative',
          flexShrink: 0,
          width,
          height,
          borderRadius: 2,
          border: '1px solid #333',
          overflow: 'hidden',
        }}
      >
        <canvas ref={baseRef} style={CANVAS_LAYER_STYLE} />
        <canvas ref={waveRef} style={CANVAS_LAYER_STYLE} />
        <canvas ref={labelsRef} style={CANVAS_LAYER_STYLE} />
        <canvas ref={lineRef} style={CANVAS_LAYER_STYLE} />
      </div>
    </Box>
  );
};
