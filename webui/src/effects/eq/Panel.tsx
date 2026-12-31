// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { Fragment, useEffect, useRef, useState } from 'react';
import { Box, Button, Divider, IconButton, ToggleButton, ToggleButtonGroup, Tooltip, useMediaQuery } from '@mui/material';
import KeyboardArrowDownIcon from '@mui/icons-material/KeyboardArrowDown';
import KeyboardArrowUpIcon from '@mui/icons-material/KeyboardArrowUp';
import { OutputMeterWidget } from './components/OutputMeterWidget';
import { ParameterFader } from './components/ParameterFader';
import { BandControlColumn } from './components/eq/BandControlColumn';
import { BANDS } from './components/eq/BandDefs';
import { SpectrumEditor } from './components/eq/SpectrumEditor';
import { useAllBandStates } from './hooks/useBandParam';
import { useJuceComboBoxIndex, useJuceToggleValue } from './hooks/useJuceParam';

// ZeroEQ の App.tsx のカードの中身（配置を変えたら、両方に入れる）。
//  部品は scripts/sync-effects.mjs が ZeroEQ から写したもの。

// 下部のバンドコントロール行の固定高（スイッチ + 3 段ノブ + 余白）。
//  バンド列の実コンテンツ: switch(24) + gap(8) + 3×(knob 34 + input - mt8) + 2×gap(8) ≈ 190
//  はみ出しを避けつつ余白を抑える目安。
const BAND_GRID_HEIGHT = 200;
// 右列（メーター / OUT フェーダー）の幅。
//  通常: メーター単独
//  折りたたみ時: 左に OUT フェーダー / 右にメーター を並べる
const RIGHT_COL_WIDTH = 80;
const RIGHT_COL_WIDTH_COLLAPSED = 130;

// EQ エディタ縦軸の ±dB レンジ選択肢。choice index ↔ dB 値の対応。
//  APVTS の EQ_DB_RANGEと必ず同じ並びにすること。
const EQ_DB_RANGE_VALUES = [3, 6, 12, 24, 32] as const;
const EQ_DB_RANGE_DEFAULT_IDX = 2; // ±12

// オールリセット: 全 11 バンドを BANDS 定義のデフォルトに戻す（on/off も含む）。
//  バンドの値を購読するのはこのボタンだけ（画面の本体はバンドの変更で再レンダしない）。
function ResetAllButton() {
  const allBandStates = useAllBandStates();
  const resetAllBands = () => {
    allBandStates.forEach((s, i) => {
      const def = BANDS[i];
      s.setOn(def.defaultOn);
      s.setFreqHz(def.defaultHz);
      s.setGainDb(def.defaultGainDb);
      s.setQ(def.defaultQ);
      s.setSlopeDb(def.defaultSlopeDb);
    });
  };
  return (
    <Button
      onClick={resetAllBands}
      size='small'
      variant='outlined'
      sx={{
        padding: '2px 8px',
        minWidth: 0,
        fontSize: '11px',
        lineHeight: 1,
        textTransform: 'none',
        color: 'rgba(255,255,255,0.4)',
        borderColor: 'rgba(255,255,255,0.12)',
        '&:hover': {
          color: 'rgba(255,255,255,0.85)',
          borderColor: 'rgba(255,255,255,0.35)',
          backgroundColor: 'rgba(255,255,255,0.04)',
        },
      }}
    >
      Reset All
    </Button>
  );
}

export function Panel() {
  // バンドの APVTS 状態はここでは購読しない（SpectrumEditor・各 BandControlColumn・
  //  ResetAllButton がそれぞれ購読する）。ここで購読すると、ノブやノードを動かすたびに
  //  画面全体が再レンダする。OUT メーターと spectrum bins の購読も各子コンポーネントに内包。

  // スペクトラム描画サイズの測定（Grid セルのサイズに追従）
  const spectrumWrapRef = useRef<HTMLDivElement | null>(null);
  const [spectrumSize, setSpectrumSize] = useState({ width: 900, height: 260 });
  useEffect(() => {
    const el = spectrumWrapRef.current;
    if (!el) return;
    const ro = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const w = Math.floor(entry.contentRect.width);
        const h = Math.floor(entry.contentRect.height);
        setSpectrumSize((prev) => (prev.width !== w || prev.height !== h ? { width: w, height: h } : prev));
      }
    });
    ro.observe(el);
    return () => ro.disconnect();
  }, []);

  // OUTPUT フェーダーの高さ = バンド列の底と揃える。
  //  ParameterFader 内訳: label(20) + slider + mb(4) + mt(2) + input area(~20) ≈ slider + 46
  //  スライダーを気持ち長めに。
  const faderHeight = BAND_GRID_HEIGHT - 50;

  // EQ 縦軸の dB レンジ切替。スペアナ内左上にコンパクトなトグル。
  //  APVTS の EQ_DB_RANGE（meta=true / 非 automatable な choice）にバインドし、
  //  プラグインを閉じて再表示してもセッション状態として復元されるようにする。
  const { index: eqDbRangeIdxRaw, setIndex: setEqDbRangeIdx } = useJuceComboBoxIndex('EQ_DB_RANGE');
  const eqDbRangeIdx = eqDbRangeIdxRaw >= 0 && eqDbRangeIdxRaw < EQ_DB_RANGE_VALUES.length
    ? eqDbRangeIdxRaw
    : EQ_DB_RANGE_DEFAULT_IDX;
  const eqDbMax = EQ_DB_RANGE_VALUES[eqDbRangeIdx];

  // スペアナ表示モード: 0=Off / 1=Pre / 2=Post / 3=Pre+Post（既定 3）。
  //  右上のトグルボタンで 0 ⇔ 3 を切替。off にすると backend が spectrumUpdate を emit しない。
  const { index: analyzerMode, setIndex: setAnalyzerMode } = useJuceComboBoxIndex('ANALYZER_MODE');
  const spectrumOn = analyzerMode !== 0;
  const toggleSpectrum = () => setAnalyzerMode(spectrumOn ? 0 : 3);

  // 下部セクション（バンドコントロール群 + OUT フェーダー）の開閉。
  //  閉じている時は OUT フェーダーが右上 (メーター widget) の左隣に並び、
  //  下部行は高さ 0 まで畳まれる。状態切替ボタンはメーター widget の右下にオーバーレイ。
  // APVTS の BOTTOM_PANEL_OPEN (meta=true / 非 automatable な bool) にバインドしてセッション間で永続化。
  const { value: bottomPanelOpen, setValue: setBottomPanelOpen } = useJuceToggleValue('BOTTOM_PANEL_OPEN', true);

  // 横幅が一定値を下回ったときは「コンパクトモード」に切り替える。
  //   - 各バンドのノブ下入力欄に付いている dB / Hz サフィックスを非表示
  //   - バンド列のカラム幅を KNOB_SIZE (34) に詰めて、列間の gap を 0 にし
  //     ディバイダー同士がくっつくまで横方向に縮められるようにする
  const isCompact = useMediaQuery('(max-width:874px)');

  return (
    <Box
      sx={{
        flex: 1,
        minHeight: 0,
        display: 'grid',
        // 折りたたみ時は右列に OUT フェーダー + メーターを並べるため幅を拡張、
        // 下部行は高さ 0 へ。
        // gap は列方向だけ意味があるので常時 1 (8px)。スペアナと右列の間に視認できる
        // 隙間を残しておくことで、折りたたみ時もフェーダーが張り付いて見えない。
        gridTemplateColumns: `1fr ${bottomPanelOpen ? RIGHT_COL_WIDTH : RIGHT_COL_WIDTH_COLLAPSED}px`,
        gridTemplateRows: `1fr ${bottomPanelOpen ? BAND_GRID_HEIGHT : 0}px`,
        gap: 1,
        pt: 2,
        px: 2,
        pb: 1,
      }}
    >
      {/* 上左: スペアナ + エディタ */}
      <Box
        ref={spectrumWrapRef}
        sx={{
          gridColumn: '1 / 2',
          gridRow: '1 / 2',
          display: 'flex',
          alignItems: 'stretch',
          justifyContent: 'stretch',
          minHeight: 0,
          minWidth: 0,
          overflow: 'hidden',
          position: 'relative',
        }}
      >
        <SpectrumEditor
          width={spectrumSize.width}
          height={spectrumSize.height}
          eqDbMax={eqDbMax}
        />
        {/* EQ 縦軸スケール切替（左上、最大値ラベルの右） */}
        <Box
          sx={{
            position: 'absolute',
            left: 27,
            top: 1,
            zIndex: 2,
          }}
        >
          <ToggleButtonGroup
            value={eqDbMax}
            exclusive
            size='small'
            onChange={(_, v) => {
              if (v === null) return;
              const i = EQ_DB_RANGE_VALUES.indexOf(v);
              if (i >= 0) setEqDbRangeIdx(i);
            }}
            sx={{
              '& .MuiToggleButton-root': {
                padding: '2px 7px',
                fontSize: '11px',
                lineHeight: 1,
                minWidth: 0,
                color: 'rgba(255,255,255,0.4)',
                border: '1px solid rgba(255,255,255,0.12)',
              },
              '& .MuiToggleButton-root.Mui-selected': {
                color: '#fff',
                backgroundColor: 'rgba(79,195,247,0.22)',
                borderColor: 'rgba(79,195,247,0.55)',
              },
            }}
          >
            {EQ_DB_RANGE_VALUES.map((v) => (
              <ToggleButton key={v} value={v}>±{v}</ToggleButton>
            ))}
          </ToggleButtonGroup>
        </Box>

        {/* 右上: Reset All + Spectrum トグル。flex-row で右端揃え。 */}
        <Box
          sx={{
            position: 'absolute',
            right: 10,
            top: 5,
            zIndex: 2,
            display: 'flex',
            gap: 0.5,
          }}
        >
          <ResetAllButton />
          <Button
            onClick={toggleSpectrum}
            size='small'
            variant='outlined'
            sx={{
              padding: '2px 8px',
              minWidth: 0,
              fontSize: '11px',
              lineHeight: 1,
              textTransform: 'none',
              color: spectrumOn ? '#fff' : 'rgba(255,255,255,0.4)',
              borderColor: spectrumOn ? 'rgba(79,195,247,0.55)' : 'rgba(255,255,255,0.12)',
              backgroundColor: spectrumOn ? 'rgba(79,195,247,0.22)' : 'transparent',
              '&:hover': {
                color: '#fff',
                borderColor: 'rgba(79,195,247,0.55)',
                backgroundColor: spectrumOn ? 'rgba(79,195,247,0.32)' : 'rgba(255,255,255,0.04)',
              },
            }}
          >
            Spectrum
          </Button>
        </Box>
      </Box>

      {/* 上右: OUT L / R メーター + dB スケール（widget が内部で meterUpdate を購読）。
          折りたたみ時は左隣に OUT フェーダーを並べる。
          メーターの右下にオーバーレイで開閉トグルボタン。 */}
      <Box
        sx={{
          gridColumn: '2 / 3',
          gridRow: '1 / 2',
          display: 'flex',
          flexDirection: 'row',
          justifyContent: 'flex-end',
          alignItems: 'flex-start',
          gap: 1,
          minHeight: 0,
          position: 'relative',
        }}
      >
        {!bottomPanelOpen && (
          <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'center', flexShrink: 0 }}>
            <ParameterFader
              parameterId='OUTPUT_GAIN'
              label='OUTPUT'
              min={-24}
              max={24}
              defaultValue={0}
              // フェーダー全体高さがメーターと揃うように slider 部を逆算
              // (label 20 + slider + mb 4 + mt 2 + input ~20 ≈ slider + 46)
              sliderHeight={Math.max(40, spectrumSize.height - 46)}
              wheelStep={1}
              wheelStepFine={0.1}
              scaleMarks={[
                { value: 24, label: '+24' },
                { value: 12, label: '+12' },
                { value: 0, label: '0' },
                { value: -12, label: '-12' },
                { value: -24, label: '-24' },
              ]}
            />
          </Box>
        )}
        <OutputMeterWidget height={spectrumSize.height} />
        {/* 開閉トグル: メーター widget の右下、dB スケール「-24」のさらに下の余白に。 */}
        <Tooltip
          arrow
          title={bottomPanelOpen ? 'Collapse bottom panel' : 'Expand bottom panel'}
        >
          <IconButton
            onClick={() => setBottomPanelOpen(!bottomPanelOpen)}
            size='small'
            sx={{
              position: 'absolute',
              right: 0,
              bottom: 0,
              width: 18,
              height: 18,
              padding: 0,
              borderRadius: 0.5,
              border: '1px solid rgba(255,255,255,0.18)',
              color: 'rgba(255,255,255,0.55)',
              backgroundColor: 'rgba(255,255,255,0.02)',
              '&:hover': {
                color: '#fff',
                borderColor: 'rgba(79,195,247,0.55)',
                backgroundColor: 'rgba(79,195,247,0.18)',
              },
            }}
          >
            {bottomPanelOpen
              ? <KeyboardArrowDownIcon sx={{ fontSize: 16 }} />
              : <KeyboardArrowUpIcon   sx={{ fontSize: 16 }} />}
          </IconButton>
        </Tooltip>
      </Box>

      {/* 下左: バンドコントロール群（space-between で可変ギャップ）。
          折りたたみ時は丸ごと非表示。 */}
      {bottomPanelOpen && (<Box
        sx={{
          gridColumn: '1 / 2',
          gridRow: '2 / 3',
          display: 'flex',
          flexDirection: 'column',
          position: 'relative',
          pl: 5,
        }}
      >
        {/* 左端の行ラベル。各ノブの縦中央に揃えるため、BandControlColumn と同じレイアウトを
            ダミー Box で再現した列を絶対配置する。 */}
        <Box sx={{
          position: 'absolute',
          left: 0,
          top: 0,
          width: 32,
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'flex-end',
          gap: 1, // BandControlColumn の gap:1 と一致
          fontSize: 12,
          color: 'text.secondary',
          lineHeight: 1,
          userSelect: 'none',
          pointerEvents: 'none',
          pr: 1, // ディバイダーとの隙間
        }}>
          {/* スイッチ行のプレースホルダー */}
          <Box sx={{ height: 24 }} />
          {/* Gain: knob + 数値入力のグループ。ラベルはノブと同じ高さ Box に中央揃え。 */}
          <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'flex-end', width: '100%' }}>
            <Box sx={{ height: 34, display: 'flex', alignItems: 'center' }}>Gain</Box>
            <Box sx={{ height: 16 }} />
          </Box>
          <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'flex-end', width: '100%' }}>
            <Box sx={{ height: 34, display: 'flex', alignItems: 'center' }}>Freq</Box>
            <Box sx={{ height: 16 }} />
          </Box>
          <Box sx={{ display: 'flex', flexDirection: 'column', alignItems: 'flex-end', width: '100%' }}>
            <Box sx={{ height: 34, display: 'flex', alignItems: 'center' }}>Q</Box>
            <Box sx={{ height: 16 }} />
          </Box>
        </Box>

        <Box
          sx={{
            flex: 1,
            display: 'flex',
            alignItems: 'flex-start',
            justifyContent: 'space-between',
            gap: isCompact ? 0 : 1,
          }}
        >
          <Divider orientation='vertical' flexItem sx={{ borderLeft: '1px solid rgba(255,255,255,0.22)', alignSelf: 'stretch' }} />
          {BANDS.map((b) => (
            <Fragment key={b.index}>
              <BandControlColumn def={b} compact={isCompact} />
              <Divider orientation='vertical' flexItem sx={{ borderLeft: '1px solid rgba(255,255,255,0.22)', alignSelf: 'stretch' }} />
            </Fragment>
          ))}
        </Box>
      </Box>)}

      {/* 下右: OUT フェーダー（ZeroComp と同じ ParameterFader）。
          折りたたみ時はメーター widget の左隣に移したのでこのセルは描画しない。 */}
      {bottomPanelOpen && (<Box
        sx={{
          gridColumn: '2 / 3',
          gridRow: '2 / 3',
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'center',
          justifyContent: 'flex-start',
        }}
      >
        <ParameterFader
          parameterId='OUTPUT_GAIN'
          label='OUTPUT'
          min={-24}
          max={24}
          defaultValue={0}
          sliderHeight={faderHeight}
          wheelStep={1}
          wheelStepFine={0.1}
          scaleMarks={[
            { value: 24, label: '+24' },
            { value: 12, label: '+12' },
            { value: 0, label: '0' },
            { value: -12, label: '-12' },
            { value: -24, label: '-24' },
          ]}
        />
      </Box>)}
    </Box>
  );
}
