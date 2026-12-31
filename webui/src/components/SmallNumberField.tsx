// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { useRef, useState } from 'react';
import { Box } from '@mui/material';
import { useNumberInputAdjust } from '../effects/gate/hooks/useNumberInputAdjust';

// 上段のカードに置く、小さな数値入力。
//  クリックで文字入力、縦ドラッグとホイールで step ずつ（修飾キーで fineStep ずつ）動かす。

const PX_PER_STEP = 4;
// 横に並ぶラベルも、この大きさに揃える
export const SMALL_FIELD_FONT_SIZE = 10;

interface SmallNumberFieldProps {
  value: number;
  min: number;
  max: number;
  step: number;
  fineStep: number;
  format: (value: number) => string;
  label: string;
  width: number;
  onChange: (value: number) => void;
  onGestureStart: () => void;
  onGestureEnd: () => void;
}

export function SmallNumberField(props: SmallNumberFieldProps) {
  const { value, min, max, step, fineStep, format, label, width, onChange, onGestureStart, onGestureEnd } = props;
  const inputRef = useRef<HTMLInputElement | null>(null);
  const dragStart = useRef(0);
  // 入力中の文字列（null = 入力していない）
  const [draft, setDraft] = useState<string | null>(null);

  const legal = (v: number, by: number) => Math.max(min, Math.min(max, Math.round(v / by) * by));
  // 文字入力とホイールは、1 回ずつがひとまとまりの操作
  const setOnce = (v: number) => {
    onGestureStart();
    onChange(v);
    onGestureEnd();
  };

  useNumberInputAdjust(inputRef, {
    onWheelStep: (direction, fine) => {
      const by = fine ? fineStep : step;
      setOnce(legal(value + direction * by, by));
    },
    onDragStart: () => {
      dragStart.current = value;
      onGestureStart();
    },
    onDragDelta: (deltaY, fine) => {
      const by = fine ? fineStep : step;
      onChange(legal(dragStart.current + Math.trunc(deltaY / PX_PER_STEP) * by, by));
    },
    onDragEnd: onGestureEnd,
  });

  const commit = () => {
    if (draft === null) return;
    const typed = Number.parseFloat(draft.replace(',', '.'));
    if (Number.isFinite(typed)) setOnce(legal(typed, fineStep));
    setDraft(null);
  };

  return (
    <Box
      component='input'
      ref={inputRef}
      className='block-host-shortcuts'
      type='text'
      inputMode='decimal'
      aria-label={label}
      title={label}
      value={draft ?? format(value)}
      onFocus={() => setDraft(format(value))}
      onChange={(e: React.ChangeEvent<HTMLInputElement>) => setDraft(e.target.value)}
      onBlur={commit}
      onKeyDown={(e: React.KeyboardEvent<HTMLInputElement>) => {
        if (e.key === 'Enter') {
          e.currentTarget.blur();
        } else if (e.key === 'Escape') {
          setDraft(null);
          // blur の commit に、破棄したあとの状態を見せる
          const el = e.currentTarget;
          requestAnimationFrame(() => el.blur());
        }
      }}
      sx={{
        width,
        p: 0,
        m: 0,
        border: 'none',
        borderBottom: '1px solid transparent',
        outline: 'none',
        background: 'transparent',
        color: 'text.primary',
        fontFamily: '"Red Hat Mono", monospace',
        fontSize: SMALL_FIELD_FONT_SIZE,
        lineHeight: '12px',
        textAlign: 'center',
        touchAction: 'none',
        '&:hover': { borderBottomColor: 'rgba(255,255,255,0.2)' },
        '&:focus': { borderBottomColor: 'primary.main' },
      }}
    />
  );
}
