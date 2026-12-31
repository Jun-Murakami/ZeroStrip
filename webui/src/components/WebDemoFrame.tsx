// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import type { ReactNode } from 'react';
import { Box, CssBaseline, GlobalStyles, ThemeProvider, Typography, useMediaQuery } from '@mui/material';
import { darkTheme } from '../theme';
import { MENU_DRAWER_WIDTH, MENU_WIDE_QUERY, WebDemoMenu } from './WebDemoMenu';
import { WebTransportBar } from './WebTransportBar';

// Web デモの外枠: 再生バー、プラグインの画面（カード）、説明文、ほかのデモへのメニュー。姉妹製品のデモと同じ並び。

const CARD_WIDTH = 900;
const CARD_HEIGHT = 640;
// プラグインの最小幅（App.tsx の MIN_WIDTH）。これより狭い窓では、潰さずに横へスクロールさせる
const CARD_MIN_WIDTH = 640;

export function WebDemoFrame({ children }: { children: ReactNode }) {
  const menuDocked = useMediaQuery(MENU_WIDE_QUERY);
  return (
    <ThemeProvider theme={darkTheme}>
      <CssBaseline />
      {/* App.css は窓にぴったり収めてスクロールを止めている。Web のページでは縦に流す */}
      <GlobalStyles styles={{ 'html body': { overflow: 'auto' }, 'body #root': { height: 'auto' } }} />
      <Box
        sx={{
          minHeight: '100vh',
          display: 'flex',
          flexDirection: 'column',
          alignItems: 'safe center',
          justifyContent: 'center',
          gap: 1.5,
          py: 3, // 製品ページの iframe（高さ 840）にスクロールなしで収まる余白
          pl: 2,
          pr: menuDocked ? `${MENU_DRAWER_WIDTH + 16}px` : 2,
        }}
      >
        <Box sx={{ width: '100%', minWidth: CARD_MIN_WIDTH, maxWidth: CARD_WIDTH }}>
          <Typography
            sx={{ px: 1.5, mb: 0.25, color: 'text.secondary', fontSize: '0.65rem', fontWeight: 600, letterSpacing: 1, textTransform: 'uppercase' }}
          >
            Input
          </Typography>
          <WebTransportBar />
        </Box>
        <Box
          sx={{
            width: '100%',
            minWidth: CARD_MIN_WIDTH,
            maxWidth: CARD_WIDTH,
            height: CARD_HEIGHT,
            overflow: 'hidden',
            borderRadius: 2,
            boxShadow: 8,
            backgroundColor: 'background.default',
          }}
        >
          {children}
        </Box>
        <Box sx={{ maxWidth: CARD_WIDTH, px: 2, textAlign: 'center' }}>
          <Typography variant='caption' color='textSecondary' component='p'>
            ZeroStrip — a zero-latency channel strip: gate, compressor, EQ and limiter in five slots you can reorder. Side-Chain listens to
            the audio being played in this demo.
          </Typography>
          <Typography variant='caption' color='textSecondary' component='p' lang='ja' sx={{ mt: 0.5 }}>
            ゲート・コンプ・EQ・リミッターを 5 つのスロットに自由に並べられる、ゼロレイテンシーのチャンネルストリップです。
          </Typography>
        </Box>
      </Box>
      <WebDemoMenu />
    </ThemeProvider>
  );
}
