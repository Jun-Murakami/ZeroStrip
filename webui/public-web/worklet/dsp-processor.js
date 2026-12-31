// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
/**
 * ZeroStrip の Web デモの AudioWorkletProcessor。
 *  再生・5 つのスロット・メーターは、すべて WASM（wasm/src/strip_engine.h）が受け持つ。
 *  ここは WASM を呼び、結果を 1/60 秒ごとに WebAudioEngine.ts へ送るだけ。
 */

const MAX_FRAMES = 2048;
const MAX_SLICES = 256;
const UPDATE_HZ = 60;

class DspProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.dsp = null;
    this.framesUntilUpdate = 0;
    this.port.onmessage = ({ data }) => {
      if (data.type === 'init') this.init(data);
      else if (this.dsp) this.receive(data);
    };
  }

  async init({ wasm, params }) {
    try {
      // STANDALONE_WASM なので、JS 側に要る関数はこの 2 つだけ（時刻は使われていない）
      const { instance } = await WebAssembly.instantiate(wasm, {
        env: { emscripten_notify_memory_growth: () => {} },
        wasi_snapshot_preview1: { clock_time_get: () => 0 },
      });
      const { exports } = instance;
      exports._initialize();
      exports.dsp_init(sampleRate, MAX_FRAMES);

      this.paramIndex = new Map();
      const bytes = new Uint8Array(exports.memory.buffer);
      for (let i = 0; i < exports.dsp_num_params(); ++i) {
        let id = '';
        for (let p = exports.dsp_param_id(i); bytes[p] !== 0; ++p) id += String.fromCharCode(bytes[p]);
        this.paramIndex.set(id, i);
      }

      this.numMeters = exports.dsp_num_meter_values();
      this.numBins = exports.dsp_num_spectrum_bins();
      this.sliceHz = exports.dsp_waveform_slice_hz();
      this.left = exports.dsp_alloc_buffer(MAX_FRAMES);
      this.right = exports.dsp_alloc_buffer(MAX_FRAMES);
      this.meters = exports.dsp_alloc_buffer(this.numMeters);
      this.peaks = exports.dsp_alloc_buffer(MAX_SLICES);
      this.reductions = exports.dsp_alloc_buffer(MAX_SLICES);
      this.pre = exports.dsp_alloc_buffer(this.numBins);
      this.post = exports.dsp_alloc_buffer(this.numBins);

      this.wasm = exports;
      this.setParams(params);
      exports.dsp_prepare();
      this.dsp = exports;
      this.port.postMessage({ type: 'ready' });
    } catch (error) {
      this.port.postMessage({ type: 'failed', message: String(error) });
    }
  }

  setParams(params) {
    for (const [id, value] of params) {
      const index = this.paramIndex.get(id);
      if (index !== undefined) this.wasm.dsp_set_param(index, value); // VU_REFERENCE は画面だけのもの
    }
  }

  receive(message) {
    const { dsp } = this;
    switch (message.type) {
      case 'params':
        this.setParams(message.params);
        break;
      case 'source':
        dsp.dsp_allocate_source(message.left.length, message.sampleRate);
        this.view(dsp.dsp_source_channel(0), message.left.length).set(message.left);
        this.view(dsp.dsp_source_channel(1), message.right.length).set(message.right);
        break;
      case 'playing':
        dsp.dsp_set_playing(message.value ? 1 : 0);
        break;
      case 'loop':
        dsp.dsp_set_loop(message.value ? 1 : 0);
        break;
      case 'seek':
        dsp.dsp_seek_normalised(message.value);
        break;
    }
  }

  // メモリは増えることがあり、増えると前の buffer は使えなくなるので、毎回作る
  view(pointer, length) {
    return new Float32Array(this.wasm.memory.buffer, pointer, length);
  }

  process(_inputs, [output]) {
    const { dsp } = this;
    if (!dsp || output.length < 2) return true;

    const frames = output[0].length;
    dsp.dsp_process_block(this.left, this.right, frames);
    output[0].set(this.view(this.left, frames));
    output[1].set(this.view(this.right, frames));

    this.framesUntilUpdate -= frames;
    if (this.framesUntilUpdate <= 0) {
      this.framesUntilUpdate += sampleRate / UPDATE_HZ;
      this.sendUpdate();
    }
    return true;
  }

  sendUpdate() {
    const { dsp } = this;
    dsp.dsp_read_meters(this.meters);
    const slices = dsp.dsp_read_waveform(this.peaks, this.reductions, MAX_SLICES);
    const spectrum = dsp.dsp_read_spectrum(this.pre, this.post);
    const copy = (pointer, length) => Array.from(this.view(pointer, length));
    this.port.postMessage({
      type: 'update',
      isPlaying: dsp.dsp_is_playing() !== 0,
      position: dsp.dsp_get_position(),
      meters: copy(this.meters, this.numMeters),
      sliceHz: this.sliceHz,
      peaks: copy(this.peaks, slices),
      reductions: copy(this.reductions, slices),
      pre: spectrum & 1 ? copy(this.pre, this.numBins) : undefined,
      post: spectrum & 2 ? copy(this.post, this.numBins) : undefined,
    });
  }
}

registerProcessor('dsp-processor', DspProcessor);
