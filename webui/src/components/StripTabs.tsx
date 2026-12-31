// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { Fragment, useState } from 'react';
import { closestCenter, DndContext, PointerSensor, useSensor, useSensors, type DragEndEvent } from '@dnd-kit/core';
import { restrictToHorizontalAxis, restrictToParentElement } from '@dnd-kit/modifiers';
import { horizontalListSortingStrategy, SortableContext, useSortable } from '@dnd-kit/sortable';
import { CSS } from '@dnd-kit/utilities';
import { Box, ButtonBase, Menu, MenuItem, Tooltip } from '@mui/material';
import KeyboardArrowDownIcon from '@mui/icons-material/KeyboardArrowDown';
import { EFFECTS, SLOT_COUNT, unitIdPrefix, unitName, unitType, type EffectType } from '../effects/types';
import { useJuceToggleValue } from '../hooks/useJuceParam';

// スロットのタブ。左から右へ音が流れる順に並ぶ。
//  1 つのタブ = [● バイパス][名前][▼ エフェクトの選択]
//   - 名前のクリックでそのスロットを開き、横へのドラッグで並べ替える（5px 動くまではクリック）
//   - ● は点灯 = 有効 / 消灯 = バイパス。押すとそのスロットも開く
//   - ▼ で種類を選ぶと、そのスロットを開く
//  左端の ● は全体のバイパス。

const TAB_HEIGHT = 28;
// ● と ▼ の幅。最小の窓（幅 640）でも名前が欠けない幅にしてある
const CELL_WIDTH = 15;
const HOVER = 'rgba(255,255,255,0.08)';
const SLOT_IDS = Array.from({ length: SLOT_COUNT }, (_, i) => `slot-${i}`);
const DIVIDER = '1px solid rgba(0,0,0,0.45)';
const MENU: ReadonlyArray<{ type: EffectType | null; name: string }> = [
  ...EFFECTS.map((effect, i) => ({ type: i as EffectType, name: effect.name })),
  { type: null, name: 'Empty' },
];

function Lamp({ lit, dark = false }: { lit: boolean; dark?: boolean }) {
  const color = dark ? 'background.paper' : 'primary.main';
  return (
    <Box
      sx={{
        width: 8,
        height: 8,
        borderRadius: '50%',
        border: '1px solid',
        borderColor: color,
        backgroundColor: lit ? color : 'transparent',
      }}
    />
  );
}

/** ● の状態と操作だけを受け持つ（空のスロットには BYPASS が無いので、タブとは分けてある） */
function BypassLamp({ unit, selected, slot, onSelect }: { unit: number; selected: boolean; slot: number; onSelect: () => void }) {
  const { value: bypassed, setValue: setBypassed } = useJuceToggleValue(`${unitIdPrefix(unit)}BYPASS`);
  return (
    <ButtonBase
      aria-label={`Bypass slot ${slot + 1}`}
      aria-pressed={bypassed}
      onClick={() => {
        setBypassed(!bypassed);
        onSelect();
      }}
      sx={{ width: '100%', height: '100%' }}
    >
      <Lamp lit={!bypassed} dark={selected} />
    </ButtonBase>
  );
}

interface SlotTabProps {
  slot: number;
  unit: number | null;
  selected: boolean;
  allBypassed: boolean;
  dragging: boolean;
  onSelect: () => void;
  onOpenMenu: (anchor: HTMLElement) => void;
}

/** 中身のあるスロットの opacity を決めるために BYPASS を読む（空のスロットは読むものが無い） */
function useDimmed(unit: number | null, allBypassed: boolean): boolean {
  // hook は条件つきで呼べないので、空のときは全体のバイパスを読んでおく（結果は同じ）
  const { value } = useJuceToggleValue(unit === null ? 'BYPASS' : `${unitIdPrefix(unit)}BYPASS`);
  return value || allBypassed;
}

function SlotTab({ slot, unit, selected, allBypassed, dragging, onSelect, onOpenMenu }: SlotTabProps) {
  const { attributes, listeners, setNodeRef, transform, transition, isDragging } = useSortable({ id: SLOT_IDS[slot] });
  const dimmed = useDimmed(unit, allBypassed);
  const name = unit === null ? 'Empty' : EFFECTS[unitType(unit)].name;
  const filled = selected && !isDragging;
  const ink = filled ? 'background.paper' : 'text.primary';
  return (
    <Box
      ref={setNodeRef}
      // ドロップした瞬間は新しい並びをその場に描くので、戻りのアニメーションはドラッグ中だけ
      style={{ transform: CSS.Translate.toString(transform), transition: dragging ? transition : undefined }}
      sx={{
        position: 'relative',
        zIndex: isDragging ? 2 : 1,
        flex: '1 1 0',
        minWidth: 0,
        height: TAB_HEIGHT,
        display: 'flex',
        alignItems: 'stretch',
        borderRadius: 0.5,
        overflow: 'hidden',
        backgroundColor: filled ? 'primary.main' : '#363636',
        border: '1px solid',
        borderColor: filled ? 'primary.main' : 'rgba(255,255,255,0.16)',
        // バイパス中は薄く（開いているタブは、どれを開いているか分かるように少し濃く残す）。持ち上げたタブはさらに薄く
        opacity: isDragging ? 0.35 : dimmed ? (filled ? 0.7 : 0.5) : 1,
      }}
    >
      {unit !== null && (
        <Box sx={{ width: CELL_WIDTH, flexShrink: 0, borderRight: DIVIDER, '&:hover': { backgroundColor: HOVER } }}>
          <BypassLamp unit={unit} selected={filled} slot={slot} onSelect={onSelect} />
        </Box>
      )}
      <Box
        {...attributes}
        {...listeners}
        aria-label={`Slot ${slot + 1}: ${name}`}
        aria-pressed={selected}
        // 同じ種類を 2 つ入れたとき、ホストのオートメーション一覧のどちらなのかを見分けるため
        title={unit === null ? undefined : unitName(unit)}
        onClick={onSelect}
        sx={{
          flex: 1,
          minWidth: 0,
          display: 'flex',
          alignItems: 'center',
          justifyContent: 'center',
          color: unit === null && !filled ? 'text.secondary' : ink,
          fontSize: '0.76rem',
          fontWeight: 600,
          lineHeight: 1,
          whiteSpace: 'nowrap',
          overflow: 'hidden',
          touchAction: 'none',
          outline: 'none',
          cursor: isDragging ? 'grabbing' : 'grab',
          '&:hover': { backgroundColor: HOVER },
        }}
      >
        {name}
      </Box>
      <ButtonBase
        aria-label={`Choose the effect of slot ${slot + 1}`}
        aria-haspopup='menu'
        onClick={(e) => onOpenMenu(e.currentTarget)}
        sx={{
          width: CELL_WIDTH,
          flexShrink: 0,
          borderLeft: DIVIDER,
          color: ink,
          '&:hover': { backgroundColor: HOVER },
        }}
      >
        <KeyboardArrowDownIcon sx={{ fontSize: 15 }} />
      </ButtonBase>
    </Box>
  );
}

interface StripTabsProps {
  units: ReadonlyArray<number | null>;
  active: number;
  onSelect: (slot: number) => void;
  onInsert: (slot: number, type: EffectType | null) => void;
  onMove: (from: number, to: number) => void;
}

export function StripTabs({ units, active, onSelect, onInsert, onMove }: StripTabsProps) {
  const { value: allBypassed, setValue: setAllBypassed } = useJuceToggleValue('BYPASS');
  const [dragging, setDragging] = useState(false);
  const [menu, setMenu] = useState<{ slot: number; anchor: HTMLElement } | null>(null);
  const sensors = useSensors(useSensor(PointerSensor, { activationConstraint: { distance: 5 } }));

  const handleDragEnd = ({ active: moved, over }: DragEndEvent) => {
    setDragging(false);
    if (over) onMove(SLOT_IDS.indexOf(String(moved.id)), SLOT_IDS.indexOf(String(over.id)));
  };

  const menuUnit = menu ? units[menu.slot] : null;
  const menuType = menuUnit === null ? null : unitType(menuUnit);

  return (
    <Box sx={{ display: 'flex', alignItems: 'center', gap: 0.75, flex: 1, minWidth: 0 }}>
      <Tooltip title={allBypassed ? 'All effects are bypassed' : 'Bypass all effects'} arrow>
        <ButtonBase
          aria-label='Bypass all effects'
          aria-pressed={allBypassed}
          onClick={() => setAllBypassed(!allBypassed)}
          sx={{ width: 16, height: TAB_HEIGHT, flexShrink: 0, borderRadius: 0.5, '&:hover': { backgroundColor: HOVER } }}
        >
          <Lamp lit={!allBypassed} />
        </ButtonBase>
      </Tooltip>
      <DndContext
        sensors={sensors}
        collisionDetection={closestCenter}
        modifiers={[restrictToHorizontalAxis, restrictToParentElement]}
        onDragStart={() => setDragging(true)}
        onDragCancel={() => setDragging(false)}
        onDragEnd={handleDragEnd}
      >
        <SortableContext items={SLOT_IDS} strategy={horizontalListSortingStrategy}>
          <Box sx={{ display: 'flex', alignItems: 'center', flex: 1, minWidth: 0 }}>
            {units.map((unit, slot) => (
              <Fragment key={SLOT_IDS[slot]}>
                {slot > 0 && (
                  <Box aria-hidden sx={{ width: 12, flexShrink: 0, textAlign: 'center', fontSize: 11, lineHeight: 1, color: 'text.secondary' }}>
                    →
                  </Box>
                )}
                <SlotTab
                  slot={slot}
                  unit={unit}
                  selected={slot === active}
                  allBypassed={allBypassed}
                  dragging={dragging}
                  onSelect={() => onSelect(slot)}
                  onOpenMenu={(anchor) => setMenu({ slot, anchor })}
                />
              </Fragment>
            ))}
          </Box>
        </SortableContext>
      </DndContext>
      <Menu
        open={menu !== null}
        anchorEl={menu?.anchor}
        onClose={() => setMenu(null)}
        anchorOrigin={{ vertical: 'bottom', horizontal: 'right' }}
        transformOrigin={{ vertical: 'top', horizontal: 'right' }}
        slotProps={{ paper: { sx: { minWidth: 96 } }, list: { sx: { py: 0.25 } } }}
      >
        {MENU.map(({ type, name }) => (
          <MenuItem
            key={name}
            selected={type === menuType}
            onClick={() => {
              if (menu) onInsert(menu.slot, type);
              setMenu(null);
            }}
            sx={{ fontSize: 13, py: 0.4, minHeight: 0, lineHeight: 1.4 }}
          >
            {name}
          </MenuItem>
        ))}
      </Menu>
    </Box>
  );
}
