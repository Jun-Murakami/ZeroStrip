// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useEffect, useRef, useState } from 'react';
import { Box, Button, Tooltip, Typography } from '@mui/material';
import LinkIcon from '@mui/icons-material/Link';
import { useJuceComboBoxIndex, useJuceToggleValue } from './hooks/useJuceParam';
import { ListenButton } from './components/ListenButton';
import { HorizontalParameter } from './components/HorizontalParameter';
import { ModeSelector } from './components/ModeSelector';
import { ParameterFader } from './components/ParameterFader';
import { RatioGraph } from './components/RatioGraph';
import { SidechainFilterControl } from './components/SidechainFilterControl';
import { GainReductionMeterBar, LevelMeterBar, LoudnessMeterBar, MeterHoldText } from './components/VUMeter';
import { WaveformView } from './components/WaveformView';
import { formatDb, formatLkfs } from './components/meterFormat';
import { resetGrHold, resetInHold, resetMetersForMode, resetOutHold, useMeterFeed } from './store/meterStore';

// ZeroGate の App.tsx のカードの中身（配置を変えたら、両方に入れる）。
//  部品は scripts/sync-effects.mjs が ZeroGate から写したもの。

type MeterMode = 'peak' | 'rms' | 'momentary';
const MODES: MeterMode[] = ['peak', 'rms', 'momentary'];
const MODE_LABEL: Record<MeterMode, string> = {
  peak: 'Peak',
  rms: 'RMS',
  momentary: 'Momentary',
};

const DB_0_24_MARKS = [0, 6, 12, 18, 24].map((value) => ({ value, label: String(value) }));
const MS_FROM_1_MARKS = [
  { value: 1, label: '1' },
  { value: 10, label: '10' },
  { value: 100, label: '100' },
  { value: 1000, label: '1k' },
];
// 境目は丸めたあとの桁で決める（float の 0.99999 を "1.00"、9.99 を "10.0" と出さない）
const formatMs = (v: number): string =>
  v < 0.995 ? v.toFixed(2) : v < 9.95 ? v.toFixed(1) : Math.round(v).toString();

export function Panel() {
  // メーター値（現在値・ピークホールド）は React の state にしない（store/meterStore.ts）。
  //  ここで state に持つと meterUpdate のたびに画面全体が再レンダするので、メーターのキャンバスと
  //  ホールドの数値表示がそれぞれストアを購読する。ホールドのリセットもストアの関数で行う。
  useMeterFeed();
  // メーターの値はモジュールに 1 つだけ置かれているので、前に開いていたユニットの値を消してから始める。
  //  外部のストアを初期化するだけで、描画はその通知で起きるので effect で行う。
  useEffect(() => {
    resetMetersForMode(0);
    resetMetersForMode(2);
    resetGrHold();
  }, []);

  const { index: meterModeIndex, setIndex: setMeterModeIndexJuce } = useJuceComboBoxIndex('METERING_MODE');
  const meterMode: MeterMode = MODES[meterModeIndex] ?? 'peak';

  // DISPLAY_MODE（0=Metering / 1=Waveform）。中央のビジュアル切替。既定は Waveform。
  const { index: displayModeIndex, setIndex: setDisplayModeIndexJuce } = useJuceComboBoxIndex('DISPLAY_MODE', 1);
  const isWaveformMode = displayModeIndex === 1;
  // Waveform モードに入る時は METERING_MODE を Peak(=0) にロック（右端の細い OUT バー用）。
  //  Trigger は toggleDisplayMode ハンドラ（useEffect で値変化を監視しない方針）。
  const toggleDisplayMode = () => {
    const next = isWaveformMode ? 0 : 1;
    setDisplayModeIndexJuce(next);
    if (next === 1 && meterModeIndex !== 0) {
      resetMetersForMode(0);
      setMeterModeIndexJuce(0);
    }
  };

  // モード切替の直前に新モードのメーターを下限へ戻す（resetMetersForMode、旧モードの値のちらつき対策）。
  const cycleMeterMode = () => {
    const next = (meterModeIndex + 1) % MODES.length;
    resetMetersForMode(next);
    setMeterModeIndexJuce(next);
  };

  // SIDECHAIN: 外部サイドチェイン検出の ON/OFF（既定 OFF）。ON のときだけ SC バスを検出ソースにする。
  const { value: sidechainOn, setValue: setSidechain } = useJuceToggleValue('SIDECHAIN', false);
  // 連続値のパラメータと MODE / SC_LISTEN はここでは購読しない（RatioGraph・ModeSelector・ListenButton・
  //  各フェーダー / スライダーがそれぞれ購読する）。ここで購読すると、フェーダーを動かすたびに
  //  画面全体が再レンダする。

  const mainRef = useRef<HTMLDivElement | null>(null);
  const [mainSize, setMainSize] = useState<{ width: number; height: number }>({ width: 620, height: 280 });
  // ウィンドウリサイズ中は WaveformView の描画を停止して負荷軽減（連続発火の debounce 検出）。
  const [isResizing, setIsResizing] = useState(false);
  useEffect(() => {
    const el = mainRef.current;
    if (!el) return;
    let debounceTimer: ReturnType<typeof setTimeout> | null = null;
    const ro = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const w = entry.contentRect.width;
        const h = entry.contentRect.height;
        setMainSize((prev) => (prev.width !== w || prev.height !== h ? { width: w, height: h } : prev));
      }
      // 連続発火中は true、最後の発火から 150ms 静寂になったら false
      setIsResizing(true);
      if (debounceTimer) clearTimeout(debounceTimer);
      debounceTimer = setTimeout(() => setIsResizing(false), 150);
    });
    ro.observe(el);
    return () => {
      ro.disconnect();
      if (debounceTimer) clearTimeout(debounceTimer);
    };
  }, []);

  // 中央エリア（グラフ + メーター群）の 1 ハーフぶんのサイズ。
  //  左半分にグラフ、右半分にメーター群を 50/50 で配置し、各半分のサイズを観測する。
  const leftHalfRef = useRef<HTMLDivElement | null>(null);
  const rightHalfRef = useRef<HTMLDivElement | null>(null);
  const [leftHalfSize, setLeftHalfSize] = useState({ width: 200, height: 200 });
  const [rightHalfSize, setRightHalfSize] = useState({ width: 200, height: 200 });
  useEffect(() => {
    const leftEl = leftHalfRef.current;
    const rightEl = rightHalfRef.current;
    if (!leftEl || !rightEl) return;
    const ro = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const w = entry.contentRect.width;
        const h = entry.contentRect.height;
        const setter = entry.target === leftEl ? setLeftHalfSize : setRightHalfSize;
        setter((prev) => (prev.width !== w || prev.height !== h ? { width: w, height: h } : prev));
      }
    });
    ro.observe(leftEl);
    ro.observe(rightEl);
    return () => ro.disconnect();
  }, []);

  // 上部バー（中央エリア上に重ねた Side-Chain / Display Mode トグル）が狭くてラベルが
  //  入りきらない時は、Side-Chain をアイコンのみ・Display Mode をラベル省略に切り替える。
  //  中央エリアの実測幅（左半分 + 右半分）で判定するので、window.innerWidth やパディング・DPI に
  //  依存せず確実に切り替わる（おおよそプラグインウィンドウ幅 560px 相当）。
  const compactTopBar = (leftHalfSize.width + rightHalfSize.width) <= 320;

  // フェーダー/メーターの縦長部分の高さ。ヘッダ36 + hold行18 + ボタン26 + 余白 = 約88 差引
  //  挙動確認のため最小高さ floor は一旦外している（負値だけ避ける）。
  const faderHeight = Math.max(0, Math.floor(mainSize.height - 72));

  // グラフ: 左半分の幅いっぱい × faderHeight に広げる（メーターバーと縦を揃えつつ、横は余った領域全てを使う）。
  //  幅と高さが異なると非正方形になるが、内部は dB 空間で描画しているため縦横比が崩れても意味は保たれる。
  //  挙動確認のため最小寸法 floor は一旦外している（負値だけ避ける）。
  const graphW = Math.max(0, Math.floor(leftHalfSize.width));
  const graphH = Math.max(0, faderHeight);

  // メーター群は右半分を幅いっぱいに使う。
  //  内訳: IN(L+R) + GR(広) + OUT(L+R) = 4 本の通常バー + GR バー(=通常の 2 本分)。合計 6 単位。
  //  グループ間に 2 つのギャップ (0.5 ≒ 4px)、グループ内（L/R 間）に 2 つのギャップ (0.25 ≒ 2px)。
  //   → gapsTotal = 8 + 4 = 12px
  //  barW = (halfWidth - 12) / 6、grBarW = 2 * barW（上限キャップなし、余った領域いっぱいに広がる）
  const meterGaps = 12;
  const unitW = Math.max(10, Math.floor((rightHalfSize.width - meterGaps) / 6));
  const barW = Math.max(12, unitW);
  const grBarW = barW * 2;

  return (
    <Box
      sx={{
        pt: 2,
        px: 2,
        pb: 1,
        flex: 1,
        minHeight: 0,
        display: 'flex',
        flexDirection: 'column',
        alignItems: 'stretch',
        gap: 2,
      }}
    >
      <Box
        ref={mainRef}
        sx={{
          width: '100%',
          flex: 1,
          minHeight: 0,
          display: 'flex',
          gap: 1,
          alignItems: 'flex-start',
          justifyContent: 'space-between',
          position: 'relative',
        }}
      >
        {/* 左: Threshold + Ratio */}
        <Box sx={{ display: 'flex', gap: 1 }}>
          <ParameterFader
            parameterId='THRESHOLD'
            label='THRESHOLD'
            sliderHeight={faderHeight}
            min={-80}
            max={0}
            defaultValue={-80}
            wheelStep={1}
            wheelStepFine={0.1}
            // 下端は OFF（何もしない）
            formatValue={(v) => (v <= -80 ? 'OFF' : v.toFixed(1))}
            scaleMarks={[
              { value: 0, label: '0' },
              { value: -12, label: '-12' },
              { value: -24, label: '-24' },
              { value: -40, label: '-40' },
              { value: -60, label: '-60' },
              { value: -80, label: 'OFF' },
            ]}
          />
          <ParameterFader
            parameterId='RATIO'
            label='RATIO'
            sliderHeight={faderHeight}
            min={1}
            max={100}
            skew='log'
            inverted
            defaultValue={4}
            wheelStep={2}
            wheelStepFine={0.5}
            formatValue={(v) => (v >= 99.95 ? '∞' : v >= 10 ? v.toFixed(0) : v.toFixed(1))}
            suffix=':1'
            scaleMarks={[
              { value: 1, label: '1' },
              { value: 2, label: '2' },
              { value: 4, label: '4' },
              { value: 8, label: '8' },
              { value: 20, label: '20' },
              { value: 100, label: '∞' },
            ]}
          />
        </Box>

        {/* 中央: Metering モード = 左半分 Graph + 右半分 メーター群
                  Waveform モード = Waveform キャンバス(広く) + 薄い GR + 薄い OUT
            両モードとも flex: 1 で残りスペースを占有。Gate/Duck と Listen は両モードで左下に残す。
            position: relative にして Metering/Waveform トグルを内側中央上部に absolute 配置する。 */}
        <Box sx={{
          display: 'flex',
          flex: 1,
          minWidth: 0,
          gap: 1,
          alignItems: 'flex-start',
          position: 'relative',
        }}>
          {/* Metering / Waveform トグル（中央 flex Box の上部中央に浮かべる）。
              CURVE / WAVEFORM ラベルは 36px ヘッダの下端にあるので、top: 0 / height: 22 の
              トグルとは Y 方向で衝突しない（ラベルは y≈30、トグルは y=0..22）。 */}
          <Box
            sx={{
              position: 'absolute',
              top: 0,
              left: 0,
              right: 0,
              mt: -0.5,
              zIndex: 2,
              display: 'flex',
              alignItems: 'center',
              justifyContent: 'space-between',
              px: 0.5,
              userSelect: 'none',
            }}
          >
            {/* 左: Side-Chain トグル（外部サイドチェイン検出の明示スイッチ）。
                "Side-Chain:" ラベルは常に表示。トグル本体は通常時 Off/On セグメント、
                compactTopBar のときは幅節約のため Link アイコン 1 個のトグルボタンに切り替える
                （状態は色 + tooltip で示す）。 */}
            <Box sx={{ display: 'flex', alignItems: 'center', userSelect: 'none' }}>
              <Typography variant='caption' sx={{ fontSize: '0.7rem', lineHeight: 1, mr: 0.5 }}>
                Side-Chain:
              </Typography>
              <Tooltip title={`Side-Chain: ${sidechainOn ? 'On' : 'Off'} — external sidechain detection`} arrow>
                {compactTopBar ? (
                  <Box
                    onClick={() => setSidechain(!sidechainOn)}
                    role='button'
                    aria-label='sidechain'
                    aria-pressed={sidechainOn}
                    sx={{
                      display: 'inline-flex',
                      alignItems: 'center',
                      justifyContent: 'center',
                      width: 22,
                      height: 17,
                      borderRadius: 1,
                      border: '1px solid',
                      borderColor: sidechainOn ? 'primary.main' : 'divider',
                      backgroundColor: sidechainOn ? 'primary.main' : 'background.paper',
                      color: sidechainOn ? 'background.paper' : 'text.secondary',
                      cursor: 'pointer',
                    }}
                  >
                    <LinkIcon sx={{ fontSize: '0.9rem' }} />
                  </Box>
                ) : (
                  <Box
                    onClick={() => setSidechain(!sidechainOn)}
                    role='button'
                    aria-label='sidechain'
                    sx={{
                      display: 'inline-flex',
                      height: 17,
                      borderRadius: 1,
                      border: '1px solid',
                      borderColor: 'divider',
                      overflow: 'hidden',
                      cursor: 'pointer',
                      userSelect: 'none',
                      fontSize: '0.7rem',
                      lineHeight: 1,
                      backgroundColor: 'background.paper',
                    }}
                  >
                    <Box
                      sx={{
                        px: 0.75,
                        display: 'flex',
                        alignItems: 'center',
                        backgroundColor: !sidechainOn ? 'primary.main' : 'transparent',
                        color: !sidechainOn ? 'background.paper' : 'text.secondary',
                      }}
                    >
                      Off
                    </Box>
                    <Box
                      sx={{
                        px: 0.75,
                        display: 'flex',
                        alignItems: 'center',
                        backgroundColor: sidechainOn ? 'primary.main' : 'transparent',
                        color: sidechainOn ? 'background.paper' : 'text.secondary',
                      }}
                    >
                      On
                    </Box>
                  </Box>
                )}
              </Tooltip>
            </Box>

            {/* 右: Display Mode（Metering / Waveform）トグル。compactTopBar 時はラベルを省略。 */}
            <Box sx={{ display: 'flex', alignItems: 'center', userSelect: 'none' }}>
              {!compactTopBar && (
                <Typography variant='caption' sx={{ fontSize: '0.7rem', lineHeight: 1, mr: 0.5 }}>
                  Display Mode:
                </Typography>
              )}
              <Tooltip title='Metering (graph + meters) ⇔ Waveform (oscilloscope)' arrow>
              <Box
                onClick={toggleDisplayMode}
                role='button'
                aria-label='display mode'
                sx={{
                  display: 'inline-flex',
                  height: 17,
                  borderRadius: 1,
                  border: '1px solid',
                  borderColor: 'divider',
                  overflow: 'hidden',
                  cursor: 'pointer',
                  userSelect: 'none',
                  fontSize: '0.7rem',
                  lineHeight: 1,
                  backgroundColor: 'background.paper',
                }}
              >
                <Box
                  sx={{
                    px: 0.75,
                    display: 'flex',
                    alignItems: 'center',
                    backgroundColor: !isWaveformMode ? 'primary.main' : 'transparent',
                    color: !isWaveformMode ? 'background.paper' : 'text.secondary',
                  }}
                >
                  Metering
                </Box>
                <Box
                  sx={{
                    px: 0.75,
                    display: 'flex',
                    alignItems: 'center',
                    backgroundColor: isWaveformMode ? 'primary.main' : 'transparent',
                    color: isWaveformMode ? 'background.paper' : 'text.secondary',
                  }}
                >
                  Waveform
                </Box>
              </Box>
            </Tooltip>
            </Box>
          </Box>
          {/* 左半分: グラフ or 波形キャンバス + 直下に Gate/Duck と Listen。
              Waveform モードでは leftHalfRef で観測した幅をそのまま WaveformView の幅に使う。 */}
          <Box
            ref={leftHalfRef}
            sx={{
              flex: 1,
              minWidth: 0,
              display: 'flex',
              flexDirection: 'column',
              alignItems: 'center',
            }}
          >
            {isWaveformMode ? (
              <WaveformView
                width={graphW}
                height={graphH}
                isResizing={isResizing}
              />
            ) : (
              <RatioGraph
                width={graphW}
                height={graphH}
              />
            )}
            {/* 右半分のメーター群には hold 行 (mt:0.5 + height:14 = 18px) があるぶん、
                左半分にも同じスペーサーを挟んで Gate/Duck と Listen を Peak ボタンと同じ Y に揃える。 */}
            <Box sx={{ mt: 0.5, height: 14, flexShrink: 0 }} />
            <Box sx={{ mt: 0.5, display: 'flex', gap: compactTopBar ? 0.5 : 1 }}>
              <ModeSelector />
              {/* 検出フィルタと同じく、Side-Chain ON のときだけ（OFF の間は効かない） */}
              {sidechainOn && <ListenButton compact={compactTopBar && !isWaveformMode} />}
            </Box>
          </Box>

          {/* 右半分: Metering モード = メーター群（IN/GR/OUT）+ Peak ボタン
                     Waveform モード = 薄い GR + 薄い OUT（IN は波形で表現されるので省略）
                                      Peak ボタンは非表示（METERING_MODE は Peak にロック） */}
          <Box
            ref={rightHalfRef}
            sx={{
              flex: isWaveformMode ? '0 0 auto' : 1,
              minWidth: 0,
              display: 'flex',
              flexDirection: 'column',
              alignItems: 'center',
            }}
          >
            {isWaveformMode ? (
              // Waveform モード: 薄い GR + 薄い OUT のみ
              <Box sx={{ display: 'flex', gap: 0.5, alignItems: 'flex-start' }}>
                {/* 薄い GR */}
                <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
                  <GainReductionMeterBar read={(m) => m.grDb} width={18} height={faderHeight} compact />
                  <Tooltip title='Reset Hold'>
                    <Box
                      onClick={resetGrHold}
                      sx={{ mt: 0.5, height: 14, display: 'flex', alignItems: 'flex-start', justifyContent: 'center', cursor: 'pointer', userSelect: 'none' }}
                    >
                      <MeterHoldText
                        read={(m) => `-${m.grHold.toFixed(1)}`}
                        sx={{ fontSize: '9px', width: 18, textAlign: 'center', lineHeight: 1 }}
                      />
                    </Box>
                  </Tooltip>
                </Box>
                {/* 薄い OUT (merged L/R) */}
                <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
                  <LevelMeterBar read={(m) => Math.max(m.outL, m.outR)} label='OUT' width={18} height={faderHeight} />
                  <Tooltip title='Reset Hold'>
                    <Box
                      onClick={resetOutHold}
                      sx={{ mt: 0.5, height: 14, display: 'flex', alignItems: 'flex-start', justifyContent: 'center', cursor: 'pointer', userSelect: 'none' }}
                    >
                      <MeterHoldText
                        read={(m) => formatDb(Math.max(m.outHoldL, m.outHoldR))}
                        sx={{ fontSize: '9px', width: 18, textAlign: 'center', lineHeight: 1 }}
                      />
                    </Box>
                  </Tooltip>
                </Box>
              </Box>
            ) : (
            <>
            <Box sx={{ display: 'flex', gap: 0.5, alignItems: 'flex-start' }}>
              {/* IN */}
              <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
                {meterMode === 'momentary' ? (
                  <>
                    <LoudnessMeterBar read={(m) => m.inLkfs} label='IN' width={barW * 2} height={faderHeight} />
                    <Tooltip title='Reset Hold'>
                      <Box
                        onClick={resetInHold}
                        sx={{
                          mt: 0.5,
                          height: 14,
                          display: 'flex',
                          alignItems: 'flex-start',
                          justifyContent: 'center',
                          cursor: 'pointer',
                          userSelect: 'none',
                        }}
                      >
                        <MeterHoldText read={(m) => formatLkfs(m.inLkfsHold)} sx={{ fontSize: '10px', lineHeight: 1 }} />
                      </Box>
                    </Tooltip>
                  </>
                ) : (
                  <>
                    <Box sx={{ position: 'relative', display: 'flex', gap: 0.25 }}>
                      <LevelMeterBar read={(m) => m.inL} label='L' width={barW} height={faderHeight} />
                      <LevelMeterBar read={(m) => m.inR} label='R' width={barW} height={faderHeight} />
                      <Typography
                        sx={{
                          position: 'absolute',
                          top: '12px',
                          left: '50%',
                          transform: 'translateX(-50%)',
                          fontSize: '9px',
                          color: 'text.secondary',
                          fontWeight: 600,
                          lineHeight: 1,
                          pointerEvents: 'none',
                        }}
                      >
                        IN
                      </Typography>
                    </Box>
                    <Tooltip title='Reset Hold'>
                      <Box
                        onClick={resetInHold}
                        sx={{
                          mt: 0.5,
                          height: 14,
                          display: 'flex',
                          alignItems: 'flex-start',
                          justifyContent: 'center',
                          gap: 0.25,
                          cursor: 'pointer',
                          userSelect: 'none',
                        }}
                      >
                        <MeterHoldText
                          read={(m) => formatDb(m.inHoldL)}
                          sx={{ fontSize: '10px', width: barW, textAlign: 'center', lineHeight: 1 }}
                        />
                        <MeterHoldText
                          read={(m) => formatDb(m.inHoldR)}
                          sx={{ fontSize: '10px', width: barW, textAlign: 'center', lineHeight: 1 }}
                        />
                      </Box>
                    </Tooltip>
                  </>
                )}
              </Box>

              {/* GR */}
              <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
                <GainReductionMeterBar read={(m) => m.grDb} width={grBarW} height={faderHeight} />
                <Tooltip title='Reset Hold'>
                  <Box
                    onClick={resetGrHold}
                    sx={{
                      mt: 0.5,
                      height: 14,
                      display: 'flex',
                      alignItems: 'flex-start',
                      justifyContent: 'center',
                      cursor: 'pointer',
                      userSelect: 'none',
                    }}
                  >
                    <MeterHoldText
                      read={(m) => `-${m.grHold.toFixed(1)}`}
                      sx={{ fontSize: '10px', width: grBarW, textAlign: 'center', lineHeight: 1 }}
                    />
                  </Box>
                </Tooltip>
              </Box>

              {/* OUT */}
              <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
                {meterMode === 'momentary' ? (
                  <>
                    <LoudnessMeterBar read={(m) => m.outLkfs} label='OUT' width={barW * 2} height={faderHeight} />
                    <Tooltip title='Reset Hold'>
                      <Box
                        onClick={resetOutHold}
                        sx={{
                          mt: 0.5,
                          height: 14,
                          display: 'flex',
                          alignItems: 'flex-start',
                          justifyContent: 'center',
                          cursor: 'pointer',
                          userSelect: 'none',
                        }}
                      >
                        <MeterHoldText read={(m) => formatLkfs(m.outLkfsHold)} sx={{ fontSize: '10px', lineHeight: 1 }} />
                      </Box>
                    </Tooltip>
                  </>
                ) : (
                  <>
                    <Box sx={{ position: 'relative', display: 'flex', gap: 0.25 }}>
                      <LevelMeterBar read={(m) => m.outL} label='L' width={barW} height={faderHeight} />
                      <LevelMeterBar read={(m) => m.outR} label='R' width={barW} height={faderHeight} />
                      <Typography
                        sx={{
                          position: 'absolute',
                          top: '12px',
                          left: '50%',
                          transform: 'translateX(-50%)',
                          fontSize: '9px',
                          color: 'text.secondary',
                          fontWeight: 600,
                          lineHeight: 1,
                          pointerEvents: 'none',
                        }}
                      >
                        OUT
                      </Typography>
                    </Box>
                    <Tooltip title='Reset Hold'>
                      <Box
                        onClick={resetOutHold}
                        sx={{
                          mt: 0.5,
                          height: 14,
                          display: 'flex',
                          alignItems: 'flex-start',
                          justifyContent: 'center',
                          gap: 0.25,
                          cursor: 'pointer',
                          userSelect: 'none',
                        }}
                      >
                        <MeterHoldText
                          read={(m) => formatDb(m.outHoldL)}
                          sx={{ fontSize: '10px', width: barW, textAlign: 'center', lineHeight: 1 }}
                        />
                        <MeterHoldText
                          read={(m) => formatDb(m.outHoldR)}
                          sx={{ fontSize: '10px', width: barW, textAlign: 'center', lineHeight: 1 }}
                        />
                      </Box>
                    </Tooltip>
                  </>
                )}
              </Box>
            </Box>

            {/* メーター群の真下中央にモード切替ボタン（Waveform モード時は非表示） */}
            <Tooltip title='Meter display mode' arrow>
              <Button
                onClick={cycleMeterMode}
                size='small'
                variant='contained'
                sx={{
                  mt: 0.5,
                  textTransform: 'none',
                  width: 92,
                  minWidth: 92,
                  px: 1,
                  py: 0.1,
                  height: 22,
                  fontSize: '0.72rem',
                  border: '1px solid',
                  borderColor: 'divider',
                  backgroundColor: 'transparent',
                  color: 'text.secondary',
                  '&:hover': { backgroundColor: 'grey.700' },
                }}
              >
                {MODE_LABEL[meterMode]}
              </Button>
            </Tooltip>
            </>
            )}
          </Box>
        </Box>

        {/* 右: Output Gain */}
        <Box>
          <ParameterFader
            parameterId='OUTPUT_GAIN'
            label='OUTPUT'
            sliderHeight={faderHeight}
            min={-24}
            max={24}
            defaultValue={0}
            wheelStep={1}
            wheelStepFine={0.1}
            scaleMarks={[
              { value: 24, label: '+24' },
              { value: 12, label: '+12' },
              { value: 6, label: '+6' },
              { value: 0, label: '0' },
              { value: -6, label: '-6' },
              { value: -12, label: '-12' },
              { value: -24, label: '-24' },
            ]}
          />
        </Box>
      </Box>

      {/* 下段: 2 カラム。
          1 段目: 検出フィルタ（SC HPF / SC LPF）。Side-Chain ON のときだけ出す（OFF の間は効かない）。
                  HPF ≤ LPF の相互制約は SidechainFilterControl 側の clampValue で担保。
          左カラム: 量と境目（Range / Hysteresis / Knee）
          右カラム: 時間（Attack / Hold / Release） */}
      <Box
        sx={{
          width: '100%',
          pt: 1,
          borderTop: '1px solid',
          borderColor: 'divider',
          display: 'grid',
          gridTemplateColumns: '1fr 1fr',
          columnGap: 3,
          rowGap: 0.5,
        }}
      >
        {sidechainOn && (
          <>
            <SidechainFilterControl
              kind='hpf'
              freqParamId='SC_HPF_HZ'
              slopeParamId='SC_HPF_SLOPE'
              otherFreqParamId='SC_LPF_HZ'
            />
            <SidechainFilterControl
              kind='lpf'
              freqParamId='SC_LPF_HZ'
              slopeParamId='SC_LPF_SLOPE'
              otherFreqParamId='SC_HPF_HZ'
            />
          </>
        )}

        {/* 左カラム */}
        <Box sx={{ display: 'flex', flexDirection: 'column', gap: 0.5, minWidth: 0 }}>
          <HorizontalParameter
            parameterId='RANGE_DB'
            label='Range'
            min={-80}
            max={0}
            skew='linear'
            defaultValue={-40}
            formatValue={(v) => v.toFixed(1)}
            unit='dB'
            wheelStep={1}
            wheelStepFine={0.1}
            // 0（何も下げない）からつまみまでを塗る。塗りの長さ = 下げる量の上限
            trackInverted
            taperFill
            marks={[
              { value: -80, label: '-80' },
              { value: -60, label: '-60' },
              { value: -40, label: '-40' },
              { value: -20, label: '-20' },
              { value: 0, label: '0' },
            ]}
          />
          <HorizontalParameter
            parameterId='HYSTERESIS_DB'
            label='Hysteresis'
            min={0}
            max={24}
            skew='linear'
            defaultValue={6}
            formatValue={(v) => v.toFixed(1)}
            unit='dB'
            wheelStep={1}
            wheelStepFine={0.1}
            marks={DB_0_24_MARKS}
          />
          <HorizontalParameter
            parameterId='KNEE_DB'
            label='Knee'
            min={0}
            max={24}
            skew='linear'
            defaultValue={6}
            formatValue={(v) => v.toFixed(1)}
            unit='dB'
            wheelStep={1}
            wheelStepFine={0.1}
            marks={DB_0_24_MARKS}
          />
        </Box>

        {/* 右カラム */}
        <Box sx={{ display: 'flex', flexDirection: 'column', gap: 0.5, minWidth: 0 }}>
          <HorizontalParameter
            parameterId='ATTACK_MS'
            label='Attack'
            min={0.01}
            max={500}
            skew='log'
            defaultValue={1}
            formatValue={formatMs}
            unit='ms'
            marks={[
              { value: 0.01, label: '0.01' },
              { value: 0.1, label: '0.1' },
              { value: 1, label: '1' },
              { value: 10, label: '10' },
              { value: 100, label: '100' },
            ]}
          />
          <HorizontalParameter
            parameterId='HOLD_MS'
            label='Hold'
            min={1}
            max={2000}
            skew='log'
            defaultValue={50}
            formatValue={formatMs}
            unit='ms'
            marks={MS_FROM_1_MARKS}
          />
          <HorizontalParameter
            parameterId='RELEASE_MS'
            label='Release'
            min={1}
            max={4000}
            skew='log'
            defaultValue={100}
            formatValue={formatMs}
            unit='ms'
            marks={MS_FROM_1_MARKS}
          />
        </Box>
      </Box>
    </Box>
  );
}
