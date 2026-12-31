// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import React from 'react';
import { Box, Tooltip } from '@mui/material';
import { useJuceComboBoxIndex } from '../hooks/useJuceParam';

// 動作モード（Gate / Duck）の切り替え。カーブの真下に置く（切り替えるとカーブが左右反転する）。

const OPTIONS: ReadonlyArray<{ label: string; description: string }> = [
  { label: 'Gate', description: 'Gate / Expander — turns the sound down while the detector is below the threshold' },
  { label: 'Duck', description: 'Ducker — turns the sound down while the detector is above the threshold' },
];

export const ModeSelector: React.FC = () => {
  const { index, setIndex } = useJuceComboBoxIndex('MODE');

  return (
    <Box
      role='group'
      aria-label='mode'
      sx={{
        display: 'flex',
        flexShrink: 0,
        height: 22,
        border: '1px solid',
        borderColor: 'divider',
        borderRadius: 1,
        overflow: 'hidden',
      }}
    >
      {OPTIONS.map(({ label, description }, i) => {
        const active = i === index;
        return (
          <Tooltip key={label} title={description} arrow>
            <Box
              onClick={() => setIndex(i)}
              role='button'
              aria-pressed={active}
              sx={{
                display: 'flex',
                alignItems: 'center',
                px: 0.75,
                fontSize: '0.72rem',
                fontWeight: active ? 600 : 400,
                lineHeight: 1,
                cursor: 'pointer',
                userSelect: 'none',
                backgroundColor: active ? 'primary.main' : 'transparent',
                color: active ? 'background.paper' : 'text.secondary',
                '&:hover': { backgroundColor: active ? 'primary.dark' : 'grey.700' },
              }}
            >
              {label}
            </Box>
          </Tooltip>
        );
      })}
    </Box>
  );
};
