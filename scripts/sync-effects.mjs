// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
//
// 4 つのエフェクトの元製品（ZeroGate / ZeroComp / ZeroEQ / ZeroLimit）と、出力の VU メーターの元製品
// （TinyVU）から、共用する部分を写す。
//   node scripts/sync-effects.mjs           違いがあれば一覧を出して終了コード 1（何も書かない）
//   node scripts/sync-effects.mjs --write   違いのあるファイルを書き直す
//
// 元製品のリポジトリは、このリポジトリの隣にあるものとして読む（無い製品は飛ばして知らせる）。
// 写したファイルは直接編集しない。直すときは元製品を直してから、このスクリプトを流す。
//
// 写すもの:
//   - 音声処理（plugin/src/dsp）とパラメータ ID、テスト用のパラメータ一覧: そのまま
//   - 画面の部品（webui/src）: 下の webTransforms で、読み書きするパラメータとイベントを
//     「いま表示しているユニット」のものに切り替えて写す
//   - TinyVU のメーター（VUMeter.tsx）: そのまま
// 写さないもの（ZeroStrip 側で書いている）:
//   - 各エフェクトの Unit クラス（元製品の PluginProcessor に当たる）
//   - webui/src/effects/<種類>/Panel.tsx（元製品の App.tsx のカードの中身に当たる）

import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const write = process.argv.includes('--write');

const commonHooks = ['hooks/useFineAdjustPointer.ts', 'hooks/useJuceParam.ts', 'hooks/useNumberInputAdjust.ts', 'types/index.ts'];
const dynamicsParts = [
  'components/HorizontalParameter.tsx',
  'components/ModeSelector.tsx',
  'components/ParameterFader.tsx',
  'components/RatioGraph.tsx',
  'components/SidechainFilterControl.tsx',
  'components/VUMeter.tsx',
  'components/WaveformView.tsx',
  'components/hiDpiCanvas.ts',
  'components/meterFormat.ts',
  'store/meterStore.ts',
];

const effects = [
  {
    name: 'gate',
    product: 'ZeroGate',
    // MomentaryProcessor は 4 製品とも同じ物なので、ここから 1 つだけ写して共用する
    dsp: ['DetectorFilter', 'Gate', 'MomentaryProcessor'],
    web: [...commonHooks, ...dynamicsParts, 'components/ListenButton.tsx'],
  },
  {
    name: 'comp',
    product: 'ZeroComp',
    dsp: ['Compressor', 'DetectorFilter'],
    web: [...commonHooks, ...dynamicsParts, 'components/AutoMakeupButton.tsx', 'hooks/useAutoMakeup.ts'],
  },
  {
    name: 'eq',
    product: 'ZeroEQ',
    dsp: ['Analyzer', 'Equalizer'],
    web: [
      ...commonHooks,
      'components/OutputMeterWidget.tsx',
      'components/ParameterFader.tsx',
      'components/levelMeterPaint.ts',
      'components/eq/BandControlColumn.tsx',
      'components/eq/BandDefs.ts',
      'components/eq/FilterIcon.tsx',
      'components/eq/InlineNumberInput.tsx',
      'components/eq/InteractiveKnob.tsx',
      'components/eq/Knob.tsx',
      'components/eq/SpectrumEditor.tsx',
      'components/eq/eqCurve.ts',
      'components/eq/numberFormat.ts',
      'hooks/hoveredBandStore.ts',
      'hooks/previewParamStore.ts',
      'hooks/useBandParam.ts',
    ],
  },
  {
    name: 'limit',
    product: 'ZeroLimit',
    dsp: ['CrossoverLR4', 'Limiter', 'MultibandLimiter'],
    web: [
      ...commonHooks,
      'components/ParameterFader.tsx',
      'components/ReleaseSection.tsx',
      'components/VUMeter.tsx',
      'components/WaveformView.tsx',
      'components/meterCanvas.ts',
      'store/meterStore.ts',
      'utils/format.ts',
    ],
  },
];

const fail = (message) => {
  console.error(`sync-effects: ${message}`);
  process.exit(2);
};

// 必ず 1 か所以上に当たる置き換え（元製品の書き方が変わったら、黙って素通りさせずに止める）
const replaceAll = (file, text, pattern, replacement) => {
  if (!pattern.test(text)) fail(`${file} に ${pattern} が見つかりません（元製品の変更に合わせて直してください）`);
  pattern.lastIndex = 0;
  return text.replace(pattern, replacement);
};

const webTransform = (file, original) => {
  let text = original;
  if (file === 'hooks/useJuceParam.ts') {
    // パラメータの読み書き: 画面の ID（THRESHOLD）を、表示中のユニットの ID（GATE2_THRESHOLD）にして引く
    text = replaceAll(file, text, /^import \{ (.*)useMemo, (.*)\} from 'react';$/gm, "import { $1$2} from 'react';");
    text = replaceAll(
      file,
      text,
      /^import (\{ getComboBoxState, getSliderState, getToggleState \} from '@juce-framework\/webview';)$/gm,
      "import type $1\nimport { useScopedComboBoxState, useScopedSliderState, useScopedToggleState } from '../../paramScope';",
    );
    text = replaceAll(
      file,
      text,
      /useMemo(?:<[^(]*>)?\(\(\) => get(Slider|Toggle|ComboBox)State\(parameterId\) \?\? null, \[parameterId\]\)/g,
      'useScoped$1State(parameterId)',
    );
  }
  // イベント: 表示中のユニットの分だけを受け取る（同じ使い方の、ZeroStrip 側の juceBridge に替える）
  text = text.replace(/from '((?:\.\.\/)+)bridge\/juce'/g, "from '$1../unitBridge'");
  if (/@juce-framework\/webview/.test(text.replace(/^import type .*$/gm, '').replace(/\/\/.*$/gm, '')) || /bridge\/juce'/.test(text))
    fail(`${file} が JUCE を直接使っています（表示中のユニットに切り替わりません）`);
  return text;
};

const jobs = [];
const productJobs = (product, addJobs) => {
  const source = resolve(root, '..', product);
  if (!existsSync(source)) {
    console.warn(`sync-effects: ${product} が隣に無いので飛ばします`);
    return;
  }
  addJobs((from, to, transform = (text) => text) => jobs.push({ from: join(source, from), to: join(root, to), transform }));
};
for (const effect of effects) productJobs(effect.product, (add) => {
  for (const name of effect.dsp)
    for (const ext of ['h', 'cpp']) add(`plugin/src/dsp/${name}.${ext}`, `plugin/src/effects/${effect.name}/dsp/${name}.${ext}`);
  add('plugin/src/ParameterIDs.h', `plugin/src/effects/${effect.name}/ParameterIDs.h`);
  add('tests/parameters.txt', `tests/effects/${effect.name}.txt`);
  for (const file of effect.web)
    add(`webui/src/${file}`, `webui/src/effects/${effect.name}/${file}`, (text) => webTransform(file, text));
});
productJobs('TinyVU', (add) => add('webui/src/components/VUMeter.tsx', 'webui/src/components/VUMeter.tsx'));

// 元製品には CRLF のファイルもあるが、このリポジトリは LF
const readLf = (path) => readFileSync(path, 'utf8').replace(/\r\n/g, '\n');

let changed = 0;
for (const { from, to, transform } of jobs) {
  const wanted = transform(readLf(from));
  if (existsSync(to) && readLf(to) === wanted) continue;
  changed += 1;
  console.log(`${write ? '更新' : '違い'}: ${relative(root, to).replaceAll('\\', '/')}`);
  if (write) {
    mkdirSync(dirname(to), { recursive: true });
    writeFileSync(to, wanted);
  }
}
console.log(changed === 0 ? `sync-effects: ${jobs.length} ファイルすべて元製品と同じです` : `sync-effects: ${changed} / ${jobs.length} ファイル`);
process.exit(changed === 0 || write ? 0 : 1);
