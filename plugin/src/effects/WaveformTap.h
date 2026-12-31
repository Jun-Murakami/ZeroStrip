// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace zs
{
    // 波形表示用に、入力のピークとゲインを約 200 Hz の刻み（slice）にまとめて渡す。
    //  読み手は画面とスマホの 2 つで、それぞれに FIFO を持つ（片方が読んでも、もう片方の分は減らない）。
    class WaveformTap
    {
    public:
        static constexpr int    kNumReaders = 2;
        static constexpr int    kFifoSize   = 2048; // 約 10 秒分
        static constexpr double kSliceHz    = 200.0;

        void prepare(double sampleRate)
        {
            sliceSize = juce::jmax(1, static_cast<int>(std::round(sampleRate / kSliceHz)));
            sliceHz.store(static_cast<float>(sampleRate / static_cast<double>(sliceSize)), std::memory_order_relaxed);
            restartSlice();
        }

        float getSliceHz() const noexcept { return sliceHz.load(std::memory_order_relaxed); }

        // メッセージスレッド: 読み始めるときは、前に残った分を捨てる
        void setEnabled(int reader, bool enabled) noexcept
        {
            auto& fifo = fifos[static_cast<size_t>(reader)];
            if (enabled)
                fifo.skip(fifo.fifo.getNumReady());
            fifo.enabled.store(enabled, std::memory_order_release);
        }

        // audio thread
        void push(const float* inputPeaks, const float* gains, int numSamples) noexcept
        {
            for (int i = 0; i < numSamples; ++i)
            {
                peak    = juce::jmax(peak, inputPeaks[i]);
                minGain = juce::jmin(minGain, gains[i]);
                if (++samplesInSlice < sliceSize)
                    continue;
                for (auto& fifo : fifos)
                    if (fifo.enabled.load(std::memory_order_acquire))
                        fifo.write(peak, minGain);
                restartSlice();
            }
        }

        void restartSlice() noexcept
        {
            samplesInSlice = 0;
            peak    = 0.0f;
            minGain = 1.0f;
        }

        // メッセージスレッド: 古い順に最大 maxSlices 個読む（リニア）。読んだ個数を返す。
        //  catchUp: 溜まりすぎていたら古い分を捨てて、表示が遅れないようにする
        int read(int reader, float* peaks, float* minGains, int maxSlices, bool catchUp) noexcept
        {
            auto& fifo = fifos[static_cast<size_t>(reader)];
            if (catchUp && fifo.fifo.getNumReady() > maxSlices * 3)
                fifo.skip(fifo.fifo.getNumReady() - maxSlices);
            return fifo.read(peaks, minGains, maxSlices);
        }

    private:
        struct Fifo
        {
            std::atomic<bool> enabled { false };
            juce::AbstractFifo fifo { kFifoSize };
            std::vector<float> peaks = std::vector<float>(kFifoSize, 0.0f);
            std::vector<float> gains = std::vector<float>(kFifoSize, 1.0f);

            void write(float newPeak, float newGain) noexcept
            {
                // 満杯なら新しい方を捨てる（読み手が 30 Hz 以上で読むので、普通は起きない）
                const auto scope = fifo.write(1);
                if (scope.blockSize1 == 0)
                    return;
                peaks[static_cast<size_t>(scope.startIndex1)] = newPeak;
                gains[static_cast<size_t>(scope.startIndex1)] = newGain;
            }

            void skip(int count) noexcept
            {
                if (count > 0)
                    fifo.read(count);
            }

            int read(float* outPeaks, float* outGains, int maxCount) noexcept
            {
                const auto scope = fifo.read(juce::jmin(maxCount, fifo.getNumReady()));
                int out = 0;
                scope.forEach([&](int index)
                {
                    outPeaks[out] = peaks[static_cast<size_t>(index)];
                    outGains[out] = gains[static_cast<size_t>(index)];
                    ++out;
                });
                return out;
            }
        };

        std::array<Fifo, kNumReaders> fifos;
        std::atomic<float> sliceHz { static_cast<float>(kSliceHz) };
        int   sliceSize      = 220;
        int   samplesInSlice = 0; // ここから下は audio thread だけ
        float peak           = 0.0f;
        float minGain        = 1.0f;
    };
} // namespace zs
