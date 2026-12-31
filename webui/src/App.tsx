// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useEffect, useState } from 'react';
import { Box, CssBaseline, GlobalStyles, Paper, ThemeProvider, Typography } from '@mui/material';
import { juceBridge } from './bridge/juce';
import { darkTheme } from './theme';
import { useHostShortcutForwarding } from './hooks/useHostShortcutForwarding';
import { useGlobalZoomGuard } from './hooks/useGlobalZoomGuard';
import { useRemote } from './hooks/useRemote';
import { useSlots } from './hooks/useSlots';
import { EffectPanel, EmptyPanel } from './components/EffectPanel';
import { GlobalDialog } from './components/GlobalDialog';
import LicenseDialog from './components/LicenseDialog';
import { OutputSection } from './components/OutputSection';
import { RemoteButton } from './components/RemoteButton';
import { ResizeHandle } from './components/ResizeHandle';
import { StripTabs } from './components/StripTabs';
import './App.css';

// ネイティブ側（PluginEditor.h の kMinWidth / kMinHeight / kStripCardHeight）と揃える。
//  上段のカードとその下のすき間で STRIP_CARD_HEIGHT。残りは、元の製品でいちばん大きな最小サイズ。
const STRIP_CARD_HEIGHT = 72;
const MIN_WIDTH = 640;
const MIN_HEIGHT = 400 + STRIP_CARD_HEIGHT;
const CARD_GAP = 8;
// Web デモ（WebDemoFrame.tsx のカードの中に、この画面がそのまま入る）
const IS_WEB = import.meta.env.VITE_RUNTIME === 'web';

const selection = (value: string) => ({ WebkitUserSelect: value, msUserSelect: value, userSelect: value });

function App() {
  // スマホリモート（JmRemote）の Remote ボタンと、スマホの Identify による枠の点滅
  const remote = useRemote(IS_WEB);
  const { units, active, select, insert, move } = useSlots();
  const [licenseOpen, setLicenseOpen] = useState(false);
  useHostShortcutForwarding();
  useGlobalZoomGuard();

  // ネイティブへの "ready" 通知（マウント時 1 回）
  useEffect(() => {
    juceBridge.whenReady(() => {
      juceBridge.callNative('system_action', 'ready');
      // 初期サイズを「設計 CSS px × ratio」に確定（MixCompare 方式）。レイアウト確定後の値を使うため次フレームで送る。
      //  第4引数の devicePixelRatio = 真のディスプレイ倍率。native の applyDisplayScale がこれを基準に
      //  Linux 埋め込み時のウィンドウ物理サイズを補正する。
      requestAnimationFrame(() => {
        juceBridge.callNative('window_action', 'apply_layout', window.innerWidth, window.innerHeight, window.devicePixelRatio);
      });
    });
  }, []);

  // 右クリック抑制。入力系要素・明示 opt-in クラス・DEV モード・Web デモは除外。
  useEffect(() => {
    const onContextMenu = (e: MouseEvent) => {
      if (import.meta.env.DEV || IS_WEB) return;
      const t = e.target as HTMLElement | null;
      if (t && !t.closest('input, textarea, select, [contenteditable="true"], .allow-contextmenu')) e.preventDefault();
    };
    window.addEventListener('contextmenu', onContextMenu, { capture: true });
    return () => window.removeEventListener('contextmenu', onContextMenu, { capture: true });
  }, []);

  const openLicenses = () => setLicenseOpen(true);
  const unit = units[active] ?? null;

  return (
    <ThemeProvider theme={darkTheme}>
      <CssBaseline />
      <GlobalStyles
        styles={{
          'html, body, #root': selection('none'),
          'input, textarea, select, [contenteditable="true"], .allow-selection': selection('text !important'),
        }}
      />
      <Box
        sx={{
          height: '100%', // #root = 窓の高さ（App.css）。Web デモではカードの高さ
          display: 'flex',
          flexDirection: 'column',
          p: 2,
          pt: 0,
          overflow: 'hidden',
          // スマホの Identify: どのインスタンスか分かるよう枠を点滅させる
          ...(remote.identifyFlash ? { outline: '3px solid', outlineColor: 'secondary.main', outlineOffset: -3 } : {}),
        }}
      >
        <Box sx={{ display: 'flex', alignItems: 'center', px: 1, py: 0.5 }}>
          <Typography
            variant='body2'
            component='div'
            sx={{ flexGrow: 1, color: 'primary.main', fontWeight: 600, cursor: 'pointer' }}
            onClick={openLicenses}
            title='Licenses'
          >
            ZeroStrip
          </Typography>
          <Box sx={{ mr: 1, display: 'flex' }}>
            <RemoteButton info={remote.info} onToggle={() => void remote.toggle()} />
          </Box>
          <Typography variant='caption' color='textPrimary' onClick={openLicenses} sx={{ cursor: 'pointer' }} title='Licenses'>
            by Jun Murakami
          </Typography>
        </Box>

        {/* 上段: スロットのタブ、出力ゲイン、VU メーター */}
        <Paper
          elevation={2}
          sx={{
            height: STRIP_CARD_HEIGHT - CARD_GAP,
            mb: `${CARD_GAP}px`,
            px: 1,
            py: 0.5,
            flexShrink: 0,
            display: 'flex',
            alignItems: 'center',
            gap: 1,
          }}
        >
          <StripTabs units={units} active={active} onSelect={select} onInsert={insert} onMove={move} />
          <OutputSection />
        </Paper>

        {/* 下段: 開いているスロットのエフェクト。元の製品のカードと同じ大きさ・同じ中身 */}
        <Paper elevation={2} sx={{ mb: 1, flex: 1, minHeight: 0, display: 'flex', flexDirection: 'column' }}>
          {unit === null ? <EmptyPanel slot={active} /> : <EffectPanel key={unit} unit={unit} />}
        </Paper>

        {!IS_WEB && <ResizeHandle minWidth={MIN_WIDTH} minHeight={MIN_HEIGHT} />}
      </Box>

      <LicenseDialog open={licenseOpen} onClose={() => setLicenseOpen(false)} />
      <GlobalDialog />
    </ThemeProvider>
  );
}

export default App;
