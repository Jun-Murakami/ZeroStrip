// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import React from 'react';
import { Button, Tooltip } from '@mui/material';
import HeadphonesIcon from '@mui/icons-material/Headphones';
import { useJuceToggleValue } from '../hooks/useJuceParam';

// 検出信号の試聴（SC_LISTEN）。ON の間は、処理した音の代わりに、フィルタを通した検出信号が出力される。
//  押したまま忘れると本来の音が出ないので、ON の色はほかのボタン（シアン）と変えて目立たせる。
export const ListenButton: React.FC<{ compact?: boolean }> = ({ compact = false }) => {
  const { value: on, setValue: setOn } = useJuceToggleValue('SC_LISTEN', false);

  return (
    <Tooltip title={`Listen: ${on ? 'On' : 'Off'} — hear the filtered detector signal instead of the output`} arrow>
      <Button
        onClick={() => setOn(!on)}
        size='small'
        variant='contained'
        aria-label='listen'
        aria-pressed={on}
        sx={{
          textTransform: 'none',
          minWidth: compact ? 24 : 64,
          px: compact ? 0 : 1,
          py: 0.1,
          height: 22,
          fontSize: '0.72rem',
          fontWeight: on ? 600 : 400,
          border: '1px solid',
          borderColor: on ? 'warning.main' : 'divider',
          backgroundColor: on ? 'warning.main' : 'transparent',
          color: on ? 'background.paper' : 'text.secondary',
          '&:hover': { backgroundColor: on ? 'warning.dark' : 'grey.700' },
        }}
      >
        {compact ? <HeadphonesIcon sx={{ fontSize: '0.9rem' }} /> : 'Listen'}
      </Button>
    </Tooltip>
  );
};
