// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import React, { useLayoutEffect, useRef } from 'react';
import { Box, Typography } from '@mui/material';
import { useJuceComboBoxIndex, useJuceSliderValue } from '../hooks/useJuceParam';
import { getMeters, subscribeMeters } from '../store/meterStore';
import { CANVAS_LAYER_STYLE, canvasDpr, fitCanvas } from './hiDpiCanvas';

// ゲート / ダッカーの静的カーブ（Input dB → Output dB）の可視化
//  x/y 範囲は 0..-80 dB。threshold, ratio, range, hysteresis, knee がリアルタイムに反映される。
//
// キャンバスを 2 枚重ね、それぞれ変わったときだけ描き直す。
//  - graph: 背景・グリッド・ユニティライン・静的カーブ・Threshold マーカー。サイズとパラメータが
//    変わったときだけ。
//  - dot: 現在の動作点ドット。検出レベル（store/meterStore.ts）が変わったフレームだけ。
// パラメータは本コンポーネントが自分で購読する（App が購読するとフェーダーを動かすたびに
//  App 全体が再レンダする）。

interface RatioGraphProps {
  width: number;
  height: number;
}

const GRAPH_MIN_DB = -80;
const GRAPH_MAX_DB = 0;
const GRID_STEP_DB = 10;

// x 軸 / y 軸を個別の長さで扱う。
//  x 軸: 左端 = GRAPH_MIN_DB, 右端 = GRAPH_MAX_DB
//  y 軸: 下端 = GRAPH_MIN_DB, 上端 = GRAPH_MAX_DB
const dbToUnit = (db: number): number => {
  const clamped = Math.max(GRAPH_MIN_DB, Math.min(GRAPH_MAX_DB, db));
  return (clamped - GRAPH_MIN_DB) / (GRAPH_MAX_DB - GRAPH_MIN_DB);
};
const dbToX = (db: number, w: number): number => dbToUnit(db) * w;
const dbToY = (db: number, h: number): number => h - dbToUnit(db) * h; // y は下向きが正なので反転

interface CurveParams {
  duck: boolean;
  thresholdDb: number;
  ratio: number;
  rangeDb: number;
  hysteresisDb: number;
  kneeDb: number;
}

/** THRESHOLD が下端なら、何もしない（OFF）。 */
const isOff = (p: CurveParams): boolean => p.thresholdDb <= GRAPH_MIN_DB;

// 静的カーブのリダクション（dB、0 以上）。DSP（plugin/src/dsp/Gate.cpp）と同じ式。
//  Gate はしきい値より下、Duck は上へ離れた量で決まる。ニーはしきい値の片側だけにある。
const reductionDb = (inDb: number, p: CurveParams): number => {
  if (isOff(p)) return 0;
  const distance = p.duck ? inDb - p.thresholdDb : p.thresholdDb - inDb;
  if (distance <= 0) return 0;
  const slope = Math.max(1, p.ratio) - 1;
  const reduction =
    distance < p.kneeDb ? (slope * distance * distance) / (2 * p.kneeDb) : slope * (distance - p.kneeDb / 2);
  return Math.min(reduction, -p.rangeDb);
};

const drawVerticalDash = (ctx: CanvasRenderingContext2D, db: number, W: number, H: number, color: string) => {
  const x = dbToX(db, W);
  ctx.strokeStyle = color;
  ctx.setLineDash([2, 3]);
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(x + 0.5, 0);
  ctx.lineTo(x + 0.5, H);
  ctx.stroke();
  ctx.setLineDash([]);
};

// graph レイヤ: 背景・グリッド・ユニティライン・静的カーブ・Threshold マーカー
const drawGraph = (ctx: CanvasRenderingContext2D, W: number, H: number, p: CurveParams) => {
  // 背景
  ctx.fillStyle = '#1a1a1a';
  ctx.fillRect(0, 0, W, H);

  // グリッド（垂直 / 水平）
  ctx.strokeStyle = '#333';
  ctx.lineWidth = 0.5;
  for (let db = GRAPH_MAX_DB - GRID_STEP_DB; db > GRAPH_MIN_DB; db -= GRID_STEP_DB) {
    const x = dbToX(db, W);
    const y = dbToY(db, H);
    ctx.beginPath();
    ctx.moveTo(x + 0.5, 0);
    ctx.lineTo(x + 0.5, H);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(0, y + 0.5);
    ctx.lineTo(W, y + 0.5);
    ctx.stroke();
  }

  // ユニティライン（1:1 参照）
  ctx.strokeStyle = 'rgba(120,120,120,0.6)';
  ctx.setLineDash([3, 3]);
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(0, H);
  ctx.lineTo(W, 0);
  ctx.stroke();
  ctx.setLineDash([]);

  // 静的カーブ。100:1 のような急な落ち込みは 1px の間に起きるので、間引かずに 1px ごとに計算する。
  //  表示下限より下がった先は、枠の下へはみ出させて切り取る（下端に沿った線を引かない）。
  ctx.strokeStyle = '#4fc3f7';
  ctx.lineWidth = 2;
  ctx.lineJoin = 'round';
  ctx.beginPath();
  for (let x = 0; x <= W; ++x) {
    const inDb = GRAPH_MIN_DB + (x / W) * (GRAPH_MAX_DB - GRAPH_MIN_DB);
    const outDb = inDb - reductionDb(inDb, p);
    const yPx = outDb < GRAPH_MIN_DB ? H + 4 : dbToY(outDb, H);
    if (x === 0) ctx.moveTo(x, yPx);
    else ctx.lineTo(x, yPx);
  }
  ctx.stroke();

  // しきい値（縦破線）と、そこからヒステリシスぶん下がった「閉じる / 戻り始める」位置（薄い縦破線）
  if (isOff(p)) return;
  drawVerticalDash(ctx, p.thresholdDb, W, H, 'rgba(255,171,0,0.6)');
  const releaseDb = p.thresholdDb - p.hysteresisDb;
  if (p.hysteresisDb > 0 && releaseDb > GRAPH_MIN_DB) drawVerticalDash(ctx, releaseDb, W, H, 'rgba(255,171,0,0.28)');
};

// dot レイヤ: 現在の動作点ドット。
//  横は検出レベル、縦はそのレベルでの静的カーブ。ZeroComp と同じく、いつもカーブの上にいる。
//  実際のリダクションは使わない。Attack / Hold / Release のぶんレベルに遅れるので、カーブから外れたり、
//  しきい値の下で 1:1 の線に乗ったりする（実際に下げている量は GR メーターに出る）。
//  表示下限より下は下端に張り付く。
const drawDot = (
  ctx: CanvasRenderingContext2D,
  W: number,
  H: number,
  p: CurveParams,
  detectorDb: number,
) => {
  ctx.clearRect(0, 0, W, H);
  if (!(detectorDb > GRAPH_MIN_DB)) return;
  const dotX = dbToX(detectorDb, W);
  const dotY = dbToY(detectorDb - reductionDb(detectorDb, p), H);
  // 外周（視認性のためのハロ）
  ctx.fillStyle = 'rgba(0,0,0,0.6)';
  ctx.beginPath();
  ctx.arc(dotX, dotY, 6, 0, Math.PI * 2);
  ctx.fill();
  // 本体（プライマリブルー）
  ctx.fillStyle = '#4fc3f7';
  ctx.beginPath();
  ctx.arc(dotX, dotY, 4, 0, Math.PI * 2);
  ctx.fill();
};

export const RatioGraph: React.FC<RatioGraphProps> = ({ width: W, height: H }) => {
  const { index: modeIndex } = useJuceComboBoxIndex('MODE');
  const { value: thresholdDb } = useJuceSliderValue('THRESHOLD');
  const { value: ratio } = useJuceSliderValue('RATIO');
  const { value: rangeDb } = useJuceSliderValue('RANGE_DB');
  const { value: hysteresisDb } = useJuceSliderValue('HYSTERESIS_DB');
  const { value: kneeDb } = useJuceSliderValue('KNEE_DB');
  const duck = modeIndex === 1;
  const graphRef = useRef<HTMLCanvasElement>(null);
  const dotRef = useRef<HTMLCanvasElement>(null);

  // サイズ・パラメータが変わったら graph とドットを描き、以後はメーターのフレームごとに
  //  動作点が変わったときだけドットを描き直す（解像度が変わったときは graph も）。
  useLayoutEffect(() => {
    const graph = graphRef.current;
    const dot = dotRef.current;
    if (!graph || !dot) return;
    const params: CurveParams = { duck, thresholdDb, ratio, rangeDb, hysteresisDb, kneeDb };
    let dpr = 0;
    let detectorDb = Number.NaN;

    const paint = () => {
      const nextDpr = canvasDpr();
      const { detectorDb: nextDetector } = getMeters();
      if (nextDpr !== dpr) {
        const ctx = fitCanvas(graph, W, H, nextDpr);
        if (ctx) drawGraph(ctx, W, H, params);
      } else if (
        nextDetector === detectorDb ||
        (!(nextDetector > GRAPH_MIN_DB) && !(detectorDb > GRAPH_MIN_DB))
      ) {
        // ドットの位置が同じ（またはドットを出さないまま）なら描き直さない。
        return;
      }
      dpr = nextDpr;
      detectorDb = nextDetector;
      const ctx = fitCanvas(dot, W, H, nextDpr);
      if (ctx) drawDot(ctx, W, H, params, detectorDb);
    };

    paint();
    return subscribeMeters(paint);
  }, [W, H, duck, thresholdDb, ratio, rangeDb, hysteresisDb, kneeDb]);

  return (
    <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
      <Box sx={{ height: 36, display: 'flex', alignItems: 'flex-end', justifyContent: 'center', pb: 0.25 }}>
        <Typography variant='caption' sx={{ fontSize: '9px', color: 'text.secondary', fontWeight: 500, lineHeight: 1 }}>
          CURVE
        </Typography>
      </Box>
      {/* graph / dot を重ねる枠。 */}
      <div
        style={{
          position: 'relative',
          flexShrink: 0,
          width: W,
          height: H,
          borderRadius: 4,
          border: '1px solid #333',
          overflow: 'hidden',
        }}
      >
        <canvas ref={graphRef} style={CANVAS_LAYER_STYLE} />
        <canvas ref={dotRef} style={CANVAS_LAYER_STYLE} />
      </div>
    </Box>
  );
};
