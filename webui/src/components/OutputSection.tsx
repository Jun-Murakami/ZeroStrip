// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useEffect, useRef, useState } from 'react';
import { Box, Tooltip, Typography } from '@mui/material';
import { juceBridge } from '../bridge/juce';
import { InteractiveKnob } from '../effects/eq/components/eq/InteractiveKnob';
import { useJuceSliderValue } from '../hooks/useJuceParam';
import { SMALL_FIELD_FONT_SIZE, SmallNumberField } from './SmallNumberField';
import { VUMeter, type VUMeterDataSource } from './VUMeter';

// 上段のカードの右端: 出力ゲイン（小さなツマミと数値）と、いちばん最後の音を測る VU メーター。
//  2 段の格子に並べ、ツマミとダイヤルの上端・下端、その下の数値どうしのベースラインを揃える。

const GAIN = { min: -24, max: 24, default: 0 };
const REFERENCE = { min: -24, max: 0 };

// ダイヤル 2 つ（64 × 35）と、そのすき間（VUMeter が幅から決める 4 px）
const DIAL_HEIGHT = 35;
const VU_WIDTH = 64 * 2 + 4;
// ダイヤルの縁（1 px）はカードの地色とほとんど同じ色なので、見えているのはその内側だけ。ツマミの弧はそこに合わせる。
//  弧は size の上端から 1 px 下に始まり、下が開いているので、見えている高さは 0.75 × size - 0.25（thickness 5 のとき）。
const DIAL_BORDER = 1;
const KNOB_SIZE = (DIAL_HEIGHT - DIAL_BORDER * 2 + 0.25) / 0.75;
const KNOB_COLUMN = 46;
const LABEL_HEIGHT = 13;
const labelText = { fontSize: SMALL_FIELD_FONT_SIZE, lineHeight: `${LABEL_HEIGHT}px`, color: 'text.secondary' };

function OutputGain() {
  const { value, state, setScaled } = useJuceSliderValue('OUTPUT_GAIN');
  const set = (v: number) => setScaled(v, GAIN.min, GAIN.max);
  const begin = () => state?.sliderDragStarted();
  const end = () => state?.sliderDragEnded();
  return (
    <>
      <Tooltip title='Output gain (Ctrl/Cmd + click to reset)' arrow>
        {/* ツマミをつかんでいる間を 1 回の操作としてホストに伝える（オートメーションの記録用） */}
        <Box
          aria-label='Output gain'
          onPointerDownCapture={begin}
          onPointerUp={end}
          onPointerCancel={end}
          // 弧の下の何もない部分は切り落とし、下の数値に重ねない
          sx={{ alignSelf: 'start', height: DIAL_HEIGHT, lineHeight: 0, overflow: 'hidden', textAlign: 'center' }}
        >
          <InteractiveKnob
            value={value}
            min={GAIN.min}
            max={GAIN.max}
            fineStep={0.1}
            size={KNOB_SIZE}
            thickness={5}
            onChange={set}
            onReset={() => set(GAIN.default)}
          />
        </Box>
      </Tooltip>
      <SmallNumberField
        label='Output gain in dB'
        value={value}
        min={GAIN.min}
        max={GAIN.max}
        step={1}
        fineStep={0.1}
        width={KNOB_COLUMN}
        // -0.04 などを "-0.0" と出さない
        format={(v) => (Math.abs(v) < 0.05 ? '0.0' : v.toFixed(1))}
        onChange={set}
        onGestureStart={begin}
        onGestureEnd={end}
      />
    </>
  );
}

function OutputVu() {
  const { value: reference, state, setScaled } = useJuceSliderValue('VU_REFERENCE');
  const [mono, setMono] = useState(false);
  // 針は VUMeter が毎フレーム読むので、値は state にしない
  const levels = useRef<{ left: number; right: number } | null>(null);
  const [sources] = useState<{ left: VUMeterDataSource; right: VUMeterDataSource }>(() => ({
    left: { getDbFS: () => levels.current?.left ?? null },
    right: { getDbFS: () => levels.current?.right ?? null },
  }));

  useEffect(() => {
    const id = juceBridge.addEventListener('vuUpdate', (data) => {
      const d = data as { numChannels: number; left: number; right: number };
      levels.current = { left: d.left, right: d.right };
      setMono(d.numChannels <= 1);
    });
    return () => juceBridge.removeEventListener(id);
  }, []);

  return (
    <>
      <Box sx={{ alignSelf: 'start', height: DIAL_HEIGHT }}>
        <VUMeter leftSource={sources.left} rightSource={sources.right} mono={mono} referenceLevel={reference} />
      </Box>
      <Tooltip title='Level that reads 0 VU, in dBFS' arrow>
        <Box sx={{ display: 'flex', alignItems: 'baseline', justifyContent: 'center' }}>
          <Typography component='span' sx={labelText}>
            0 VU =
          </Typography>
          <SmallNumberField
            label='Level that reads 0 VU, in dBFS'
            value={reference}
            min={REFERENCE.min}
            max={REFERENCE.max}
            step={1}
            fineStep={1}
            width={26}
            format={(v) => v.toFixed(0)}
            onChange={(v) => setScaled(v, REFERENCE.min, REFERENCE.max)}
            onGestureStart={() => state?.sliderDragStarted()}
            onGestureEnd={() => state?.sliderDragEnded()}
          />
          <Typography component='span' sx={labelText}>
            dB
          </Typography>
        </Box>
      </Tooltip>
    </>
  );
}

export function OutputSection() {
  return (
    <Box
      sx={{
        flexShrink: 0,
        display: 'grid',
        gridAutoFlow: 'column',
        gridTemplateColumns: `${KNOB_COLUMN}px ${VU_WIDTH}px`,
        gridTemplateRows: `${DIAL_HEIGHT}px ${LABEL_HEIGHT}px`,
        columnGap: 0.75,
        // 合計を偶数にして、カードの中央に置いても 0.5 px ずれないようにする
        rowGap: '4px',
        // 数値の段だけ。ツマミとダイヤルは上端で揃える（中の文字の基準線の決め方が WebKit と Chromium で違い、
        //  基準線で揃えると macOS と Linux でダイヤルが 9 px 下がる）
        alignItems: 'baseline',
      }}
    >
      <OutputGain />
      <OutputVu />
    </Box>
  );
}
