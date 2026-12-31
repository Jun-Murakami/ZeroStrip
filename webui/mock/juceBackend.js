// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
//
// DAW もプラグインも使わずに、画面だけをブラウザで確かめるための、プラグイン側の代わり（npm run dev:mock）。
//  パラメータの一覧は tests/parameters.txt から（vite.config.mock.ts が window.__MOCK_PARAMETERS__ に入れる）。
//  メーター・波形・スペクトラムは、それらしく動く作り物。プラグインには入らない。
(() => {
  const SLOTS = 5;
  const LETTERS = ['GATE', 'COMP', 'EQ', 'LIMIT'];

  const parameters = new Map();
  for (const line of window.__MOCK_PARAMETERS__) {
    const [id, name, unit, defaultText, curveText, , choicesText] = line.split(' | ').map((part) => part.trim());
    const curve = curveText.replace('0..1:', '').trim().split(' ').map(Number);
    const choices = choicesText ? choicesText.split(', ') : null;
    const kind = choices ? 'comboBox' : curve.join(' ') === '0 0 1 1 1' ? 'toggle' : 'slider';
    const [start, , middle, , end] = curve;
    parameters.set(id, {
      name,
      unit,
      kind,
      choices,
      value: Number(defaultText.replace('default', '')),
      initial: Number(defaultText.replace('default', '')),
      start,
      end,
      skew: Math.log(0.5) / Math.log((middle - start) / (end - start)),
    });
  }

  const listeners = new Map();
  let nextListener = 1;
  const send = (event, data) => {
    for (const [, callback] of listeners.get(event) ?? []) callback(data);
  };
  const channel = (id) => `__juce__${parameters.get(id).kind}${id}`;

  const sendValue = (id) => {
    const p = parameters.get(id);
    const value = p.kind === 'toggle' ? p.value >= 0.5 : p.kind === 'comboBox' ? p.value / (p.choices.length - 1) : p.value;
    send(channel(id), { eventType: 'valueChanged', value });
  };
  const sendAll = (id) => {
    const p = parameters.get(id);
    send(channel(id), {
      eventType: 'propertiesChanged',
      ...(p.kind === 'comboBox' ? { choices: p.choices } : {}),
      ...(p.kind === 'slider'
        ? { start: p.start, end: p.end, skew: p.skew, label: p.unit, numSteps: 0x7fffffff, interval: 0 }
        : {}),
      name: p.name,
      parameterIndex: [...parameters.keys()].indexOf(id),
    });
    sendValue(id);
  };
  const setValue = (id, value) => {
    parameters.get(id).value = value;
    sendValue(id);
  };

  // ---- ネイティブ関数 ----------------------------------------------------------------------
  const slotIds = Array.from({ length: SLOTS }, (_, i) => `SLOT_${i + 1}`);
  const layout = () => slotIds.map((id) => parameters.get(id).value);
  const setLayout = (values) => values.forEach((value, i) => setValue(slotIds[i], value));
  const remote = { available: true, enabled: true, running: false, connected: false, status: 'mock' };

  const functions = {
    strip_action(action, a, b) {
      const values = layout();
      if (action === 'insert') {
        let value = 0;
        if (b >= 0) {
          const first = b * SLOTS + 1;
          value = first;
          while (values.some((v, i) => i !== a && v === value)) ++value;
          const prefix = `${LETTERS[b]}${value - first + 1}_`;
          for (const [id, p] of parameters) if (id.startsWith(prefix)) setValue(id, p.initial);
        }
        values[a] = value;
        setLayout(values);
      } else if (action === 'move') {
        values.splice(b, 0, ...values.splice(a, 1));
        const order = [0, 1, 2, 3, 4];
        order.splice(b, 0, ...order.splice(a, 1));
        setLayout(values);
        setValue('ACTIVE_SLOT', order.indexOf(parameters.get('ACTIVE_SLOT').value));
      }
      return layout();
    },
    window_action: () => true,
    system_action: () => true,
    open_url: () => true,
    remote_action(action) {
      if (action === 'toggle') remote.connected = remote.running = !remote.connected;
      return { ...remote, hubRunning: true };
    },
  };

  const receive = (event, data) => {
    if (event === '__juce__invoke') {
      const result = functions[data.name]?.(...data.params) ?? null;
      setTimeout(() => send('__juce__complete', { promiseId: data.resultId, result }), 5);
      return;
    }
    const match = /^__juce__(slider|toggle|comboBox)(.+)$/.exec(event);
    if (!match || !parameters.has(match[2])) return;
    const id = match[2];
    const p = parameters.get(id);
    if (data.eventType === 'requestInitialUpdate') setTimeout(() => sendAll(id));
    else if (data.eventType === 'valueChanged') {
      p.value =
        p.kind === 'toggle' ? Number(data.value) : p.kind === 'comboBox' ? Math.round(data.value * (p.choices.length - 1)) : data.value;
    } else (window.__MOCK_GESTURES__ ??= []).push(`${data.eventType} ${id}`);
  };

  const ofKind = (kind) => [...parameters].filter(([, p]) => p.kind === kind).map(([id]) => id);
  window.__MOCK__ = { parameters, setValue };
  window.__JUCE__ = {
    backend: {
      addEventListener(event, callback) {
        const handle = [event, nextListener++];
        if (!listeners.has(event)) listeners.set(event, new Map());
        listeners.get(event).set(handle[1], callback);
        return handle;
      },
      removeEventListener: ([event, id]) => listeners.get(event)?.delete(id),
      emitEvent: receive,
      emitByBackend() {},
    },
    postMessage() {},
    initialisationData: {
      __juce__platform: ['mock'],
      __juce__functions: Object.keys(functions),
      __juce__registeredGlobalEventIds: [],
      __juce__sliders: ofKind('slider'),
      __juce__toggles: ofKind('toggle'),
      __juce__comboBoxes: ofKind('comboBox'),
    },
  };

  // ---- メーター・波形・スペクトラム ---------------------------------------------------------
  const SLICE_HZ = 200;
  const levelAt = (t) => {
    const beat = t % 0.5;
    return -8 - (window.__MOCK_DECAY__ ?? 46) * Math.min(1, beat / 0.42) + 3 * Math.sin(t * 7.3);
  };
  let last = performance.now();
  setInterval(() => {
    const now = performance.now();
    const t = now / 1000;
    const db = levelAt(t);
    const vu = -20 + 5 * Math.sin(t * 2.1);
    send('vuUpdate', { numChannels: window.__MOCK_MONO__ ? 1 : 2, left: vu, right: vu - 1.5 + Math.sin(t * 3.7) });

    const value = layout()[parameters.get('ACTIVE_SLOT').value];
    const slices = Math.floor(((now - last) / 1000) * SLICE_HZ);
    last += (slices * 1000) / SLICE_HZ;
    if (value === 0) return;
    const unit = value - 1;
    const type = Math.floor(unit / SLOTS);
    const prefix = `${LETTERS[type]}${(unit % SLOTS) + 1}_`;
    if (type === 2) {
      const side = { peakLeft: db, peakRight: db - 1, rmsLeft: db - 9, rmsRight: db - 10, momentary: -18 };
      send('meterUpdate', { unit, input: side, output: side });
      const bins = Array.from({ length: 256 }, (_, i) => -30 - i * 0.2 + 8 * Math.sin(i * 0.31 + t * 4) + 6 * Math.sin(i * 0.07 - t * 3));
      send('spectrumUpdate', { unit, numBins: 256, pre: bins, post: bins.map((v) => v - 3) });
      return;
    }
    const threshold = parameters.get(`${prefix}THRESHOLD`).value;
    const reduction = (level) =>
      type === 0 ? Math.max(0, Math.min(40, (threshold - level) * 3)) : Math.max(0, (level - threshold) * (type === 1 ? 0.75 : 1));
    const mode = parameters.get(`${prefix}METERING_MODE`).value;
    const side = (level) =>
      mode === 2
        ? { momentary: level - 8 }
        : mode === 1
          ? { rmsLeft: level - 9, rmsRight: level - 10 }
          : { truePeakLeft: level, truePeakRight: level - 1 };
    send('meterUpdate', {
      unit,
      meteringMode: mode,
      input: side(db),
      output: side(db - reduction(db)),
      grDb: reduction(db),
      detectorDb: db,
    });
    if (slices > 0) {
      const levels = Array.from({ length: slices }, (_, i) => levelAt(t - (slices - i) / SLICE_HZ));
      send('waveformUpdate', { unit, sliceHz: SLICE_HZ, peaks: levels.map((v) => 10 ** (v / 20)), grDb: levels.map(reduction) });
    }
  }, 1000 / 60);
})();
