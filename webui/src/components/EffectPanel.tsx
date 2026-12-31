// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useEffect } from 'react';
import { Box, Typography } from '@mui/material';
import { Panel as GatePanel } from '../effects/gate/Panel';
import { Panel as CompPanel } from '../effects/comp/Panel';
import { Panel as EqPanel } from '../effects/eq/Panel';
import { Panel as LimitPanel } from '../effects/limit/Panel';
import { ParamScope } from '../effects/paramScope';
import { unitIdPrefix, unitType } from '../effects/types';
import { setShownUnit } from '../effects/unitBridge';
import { useJuceToggleValue } from '../hooks/useJuceParam';

const PANELS = [GatePanel, CompPanel, EqPanel, LimitPanel];

/** 開いているユニットの画面。別のユニットに替えるときは key を替えて作り直す（前の状態を持ち越さない） */
export function EffectPanel({ unit }: { unit: number }) {
  const prefix = unitIdPrefix(unit);
  const { value: bypassed } = useJuceToggleValue(`${prefix}BYPASS`);
  const { value: allBypassed } = useJuceToggleValue('BYPASS');
  const Panel = PANELS[unitType(unit)];

  useEffect(() => {
    setShownUnit(unit);
    return () => setShownUnit(-1);
  }, [unit]);

  return (
    <Box
      sx={{
        flex: 1,
        minHeight: 0,
        display: 'flex',
        flexDirection: 'column',
        // バイパス中は薄くする。値は読めて、操作もできる
        opacity: bypassed || allBypassed ? 0.45 : 1,
        transition: 'opacity 120ms ease',
      }}
    >
      <ParamScope value={prefix}>
        <Panel />
      </ParamScope>
    </Box>
  );
}

export function EmptyPanel({ slot }: { slot: number }) {
  return (
    <Box sx={{ flex: 1, display: 'flex', flexDirection: 'column', alignItems: 'center', justifyContent: 'center', gap: 0.5 }}>
      <Typography sx={{ color: 'text.secondary', fontSize: '0.95rem' }}>Slot {slot + 1} is empty</Typography>
      <Typography sx={{ color: 'text.secondary', fontSize: '0.75rem' }}>Choose an effect from the ▼ on its tab</Typography>
    </Box>
  );
}
