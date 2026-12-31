// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
// JS 側（AudioWorklet）が呼ぶ C ABI。中身は strip_engine.h。
//  どの関数も、dsp_init の後に呼ぶこと。
#include "strip_engine.h"

#include <emscripten.h>

#include <cstdlib>

namespace
{
    std::unique_ptr<zs_wasm::StripEngine> engine;
}

extern "C"
{
    EMSCRIPTEN_KEEPALIVE void dsp_init(double sampleRate, int maxBlockSize)
    {
        engine = std::make_unique<zs_wasm::StripEngine>(sampleRate, maxBlockSize);
    }

    EMSCRIPTEN_KEEPALIVE float* dsp_alloc_buffer(int numFloats)
    {
        return static_cast<float*>(std::malloc(sizeof(float) * static_cast<size_t>(numFloats)));
    }

    // ---- 音源と再生 ----
    EMSCRIPTEN_KEEPALIVE void   dsp_allocate_source(int numSamples, double sampleRate) { engine->player.allocate(numSamples, sampleRate); }
    EMSCRIPTEN_KEEPALIVE float* dsp_source_channel(int channel) { return engine->player.channel(channel); }
    EMSCRIPTEN_KEEPALIVE void   dsp_set_playing(int playing) { engine->player.setPlaying(playing != 0); }
    EMSCRIPTEN_KEEPALIVE int    dsp_is_playing() { return engine->player.isPlaying() ? 1 : 0; }
    EMSCRIPTEN_KEEPALIVE void   dsp_set_loop(int loop) { engine->player.setLoop(loop != 0); }
    EMSCRIPTEN_KEEPALIVE void   dsp_seek_normalised(double proportion) { engine->player.seekNormalised(proportion); }
    EMSCRIPTEN_KEEPALIVE int    dsp_consume_stopped_at_end() { return engine->player.consumeStoppedAtEnd() ? 1 : 0; }
    EMSCRIPTEN_KEEPALIVE double dsp_get_position() { return engine->player.positionSeconds(); }
    EMSCRIPTEN_KEEPALIVE double dsp_get_duration() { return engine->player.durationSeconds(); }

    // ---- パラメータ。番号と ID の対応は、JS が最初に dsp_param_id で調べる ----
    EMSCRIPTEN_KEEPALIVE int         dsp_num_params() { return engine->numParameters(); }
    EMSCRIPTEN_KEEPALIVE const char* dsp_param_id(int index) { return engine->parameterId(index); }
    EMSCRIPTEN_KEEPALIVE void        dsp_set_param(int index, float value) { engine->setParameter(index, value); }
    // いまのパラメータで始め直す（最初の設定を入れた後に 1 回）
    EMSCRIPTEN_KEEPALIVE void        dsp_prepare() { engine->prepare(); }

    // ---- 処理と表示 ----
    EMSCRIPTEN_KEEPALIVE void  dsp_process_block(float* left, float* right, int numSamples) { engine->process(left, right, numSamples); }
    EMSCRIPTEN_KEEPALIVE int   dsp_num_meter_values() { return zs_wasm::StripEngine::kNumMeterValues; }
    EMSCRIPTEN_KEEPALIVE void  dsp_read_meters(float* out) { engine->readMeters(out); }
    EMSCRIPTEN_KEEPALIVE int   dsp_read_waveform(float* peaks, float* reductionsDb, int maxSlices)
    {
        return engine->readWaveform(peaks, reductionsDb, maxSlices);
    }
    EMSCRIPTEN_KEEPALIVE float dsp_waveform_slice_hz() { return engine->waveformSliceHz(); }
    EMSCRIPTEN_KEEPALIVE int   dsp_num_spectrum_bins() { return zs_wasm::StripEngine::kNumSpectrumBins; }
    EMSCRIPTEN_KEEPALIVE int   dsp_read_spectrum(float* pre, float* post) { return engine->readSpectrum(pre, post); }
}
