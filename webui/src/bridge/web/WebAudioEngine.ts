// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami

// Web デモの音。AudioWorklet（public-web/worklet/dsp-processor.js）の中で、プラグインと同じ C++ を WASM で動かす。
//  ここは、その起動、音源の読み込み、パラメータの受け渡しと、プラグインと同じ形のイベント
//  （meterUpdate など。PluginEditor.cpp の emit* と揃える）を出すところ。

const SAMPLE_URL = '/audio/ZeroStripDemo.mp3';
// 読み込んだ音はすべてメモリに広げるので、長すぎるファイルは断る
const MAX_SOURCE_MINUTES = 15;

export interface Transport {
  isPlaying: boolean;
  /** 秒 */
  position: number;
  duration: number;
  loop: boolean;
  /** 起動中か、ファイルの読み込み中 */
  loading: boolean;
  sourceName: string;
}

type EventListener = (data: unknown) => void;

/** wasm/src/strip_engine.h の MeterIndex と同じ並び */
type MeterValues = [
  unit: number, mode: number,
  inPeakL: number, inPeakR: number, outPeakL: number, outPeakR: number,
  inRmsL: number, inRmsR: number, outRmsL: number, outRmsR: number,
  inMomentary: number, outMomentary: number,
  grDb: number, detectorDb: number,
  vuL: number, vuR: number,
];

interface UpdateMessage {
  type: 'update';
  isPlaying: boolean;
  position: number;
  meters: MeterValues;
  sliceHz: number;
  peaks: number[];
  reductions: number[];
  pre?: number[];
  post?: number[];
}
type WorkletMessage = UpdateMessage | { type: 'ready' } | { type: 'failed'; message: string };

class WebAudioEngine {
  private context: AudioContext | null = null;
  private node: AudioWorkletNode | null = null;
  private starting: Promise<void> | null = null;

  private params = new Map<string, number>();
  private changedParams = new Map<string, number>();

  private transport: Transport = {
    isPlaying: false,
    position: 0,
    duration: 0,
    loop: true,
    loading: false,
    sourceName: SAMPLE_URL.split('/').pop()!,
  };
  private transportListeners = new Set<() => void>();
  private eventListeners = new Map<string, Set<EventListener>>();

  // ---- 起動 ------------------------------------------------------------------------------

  /**
   * 音を出せるようにする（2 回目からは、最初の Promise を返すだけ）。
   *  必ずクリックやタップのハンドラの中で、await を挟まずに呼ぶ。iOS は、その同期の間に AudioContext を作り、
   *  resume し、無音を鳴らしておかないと、後から音が出ない。
   */
  start(): Promise<void> {
    this.starting ??= this.startInGesture().catch((error: unknown) => {
      void this.context?.close();
      this.context = null;
      this.node = null;
      this.starting = null; // 次の操作でやり直せるようにする
      this.setTransport({ loading: false });
      throw error;
    });
    return this.starting;
  }

  private async startInGesture(): Promise<void> {
    const context = new AudioContext();
    this.context = context;
    const resumed = context.resume();
    const silence = context.createBufferSource();
    silence.buffer = context.createBuffer(1, 128, context.sampleRate);
    silence.connect(context.destination);
    silence.start();

    this.setTransport({ loading: true });
    await resumed;
    const [wasm, sample] = await Promise.all([
      fetchBytes('/wasm/zerostrip_dsp.wasm'), // Safari は WebAssembly.Module を worklet へ渡せないので、バイト列のまま渡す
      fetchBytes(SAMPLE_URL).then((bytes) => context.decodeAudioData(bytes)),
      context.audioWorklet.addModule('/worklet/dsp-processor.js'),
    ]);

    const node = new AudioWorkletNode(context, 'dsp-processor', {
      numberOfInputs: 0,
      numberOfOutputs: 1,
      outputChannelCount: [2],
    });
    await new Promise<void>((resolve, reject) => {
      node.port.onmessage = ({ data }: MessageEvent<WorkletMessage>) => {
        if (data.type === 'ready') resolve();
        else if (data.type === 'failed') reject(new Error(data.message));
        else this.handleUpdate(data);
      };
      node.port.postMessage({ type: 'init', wasm, params: [...this.params] }, [wasm]);
      // ここから 'ready' までに変わった分は、flushParams が後から送る（worklet は届いた順に処理する）
      this.changedParams.clear();
    });
    node.connect(context.destination);
    this.node = node;
    this.flushParams();
    node.port.postMessage({ type: 'loop', value: this.transport.loop });
    this.setSource(sample, this.transport.sourceName);
  }

  // ---- 音源と再生 ------------------------------------------------------------------------

  private setSource(audio: AudioBuffer, sourceName: string): void {
    const left = audio.getChannelData(0).slice();
    const right = audio.getChannelData(Math.min(1, audio.numberOfChannels - 1)).slice();
    this.node?.port.postMessage({ type: 'source', left, right, sampleRate: audio.sampleRate }, [left.buffer, right.buffer]);
    this.setTransport({ isPlaying: false, position: 0, duration: audio.duration, loading: false, sourceName });
  }

  /** start() と同じく、クリックのハンドラの中で start() を呼んでおくこと */
  async loadFile(file: File): Promise<void> {
    await this.start();
    this.setTransport({ loading: true });
    try {
      const audio = await this.context!.decodeAudioData(await file.arrayBuffer());
      if (audio.duration > MAX_SOURCE_MINUTES * 60) throw new Error(`The demo plays files up to ${MAX_SOURCE_MINUTES} minutes.`);
      this.setSource(audio, file.name);
    } finally {
      this.setTransport({ loading: false });
    }
  }

  async play(): Promise<void> {
    await this.start();
    // 他のアプリに割り込まれた後などは止まっている
    if (this.context!.state !== 'running') await this.context!.resume();
    this.node!.port.postMessage({ type: 'playing', value: true });
    this.setTransport({ isPlaying: true });
  }

  pause(): void {
    this.node?.port.postMessage({ type: 'playing', value: false });
    this.setTransport({ isPlaying: false });
  }

  seek(position: number): void {
    if (this.transport.duration <= 0) return;
    this.node?.port.postMessage({ type: 'seek', value: position / this.transport.duration });
    this.setTransport({ position });
  }

  setLoop(loop: boolean): void {
    this.node?.port.postMessage({ type: 'loop', value: loop });
    this.setTransport({ loop });
  }

  // useSyncExternalStore 用
  getTransport = (): Transport => this.transport;
  subscribeTransport = (listener: () => void): (() => void) => {
    this.transportListeners.add(listener);
    return () => this.transportListeners.delete(listener);
  };
  private setTransport(change: Partial<Transport>): void {
    this.transport = { ...this.transport, ...change };
    this.transportListeners.forEach((listener) => listener());
  }

  // ---- パラメータ ------------------------------------------------------------------------

  /**
   * 音が出る前の値も覚えておき、起動するときにまとめて渡す。
   *  1 回の操作で変わった分は 1 つのメッセージで送る（並べ替えの途中の並びで音を作らせないため）。
   */
  setParam(id: string, value: number): void {
    this.params.set(id, value);
    if (this.changedParams.size === 0) queueMicrotask(() => this.flushParams());
    this.changedParams.set(id, value);
  }

  private flushParams(): void {
    if (!this.node || this.changedParams.size === 0) return;
    this.node.port.postMessage({ type: 'params', params: [...this.changedParams] });
    this.changedParams.clear();
  }

  // ---- イベント --------------------------------------------------------------------------

  addEventListener(event: string, listener: EventListener): () => void {
    if (!this.eventListeners.has(event)) this.eventListeners.set(event, new Set());
    const listeners = this.eventListeners.get(event)!;
    listeners.add(listener);
    return () => listeners.delete(listener);
  }

  private emit(event: string, data: unknown): void {
    this.eventListeners.get(event)?.forEach((listener) => listener(data));
  }

  private handleUpdate({ isPlaying, position, meters, sliceHz, peaks, reductions, pre, post }: UpdateMessage): void {
    // 60 Hz で来るが、時刻の表示は 0.1 秒ごとで足りる
    if (isPlaying !== this.transport.isPlaying || Math.abs(position - this.transport.position) >= 0.1)
      this.setTransport({ isPlaying, position });

    const [unit, mode, inPeakL, inPeakR, outPeakL, outPeakR, inRmsL, inRmsR, outRmsL, outRmsR,
           inMomentary, outMomentary, grDb, detectorDb, vuL, vuR] = meters;
    this.emit('vuUpdate', { numChannels: 2, left: vuL, right: vuR });
    if (unit < 0) return; // 空のスロットを開いている

    // EQ の画面は peak* を、ほかは truePeak* を読む
    const side = (peakL: number, peakR: number, rmsLeft: number, rmsRight: number, momentary: number) => ({
      peakLeft: peakL, peakRight: peakR, truePeakLeft: peakL, truePeakRight: peakR, rmsLeft, rmsRight, momentary,
    });
    this.emit('meterUpdate', {
      unit,
      meteringMode: mode,
      input: side(inPeakL, inPeakR, inRmsL, inRmsR, inMomentary),
      output: side(outPeakL, outPeakR, outRmsL, outRmsR, outMomentary),
      grDb,
      detectorDb,
    });
    if (peaks.length > 0) this.emit('waveformUpdate', { unit, sliceHz, peaks, grDb: reductions });
    if (pre || post) this.emit('spectrumUpdate', { unit, numBins: (pre ?? post)!.length, pre, post });
  }
}

async function fetchBytes(url: string): Promise<ArrayBuffer> {
  const response = await fetch(url);
  if (!response.ok) throw new Error(`${url}: ${response.status}`);
  return response.arrayBuffer();
}

export const webAudioEngine = new WebAudioEngine();
