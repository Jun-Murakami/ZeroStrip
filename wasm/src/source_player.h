// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace zs_wasm
{
    // Web デモの音源（ステレオの PCM 1 本）と、再生・停止・シーク・ループ。
    //  姉妹製品の wasm/src/dsp_engine.h にあるものと同じ動き。プラグインでは DAW がこの役をする。
    class SourcePlayer
    {
    public:
        void prepare(double outputSampleRate) noexcept { outputRate = outputSampleRate; }

        // 音源の長さを決める。中身は、続けて channel(0) と channel(1) に書き込む（二重に持たないため）
        void allocate(int numSamples, double sampleRate)
        {
            clear();
            left.resize(static_cast<size_t>(std::max(0, numSamples)));
            right.resize(left.size());
            sourceRate = std::isfinite(sampleRate) && sampleRate > 0.0 ? sampleRate : outputRate;
        }
        float* channel(int index) noexcept { return (index == 0 ? left : right).data(); }

        void clear() noexcept
        {
            std::vector<float>().swap(left); // メモリも返す
            std::vector<float>().swap(right);
            position = 0.0;
            playing = stoppedAtEnd = false;
        }

        void setPlaying(bool shouldPlay) noexcept
        {
            if (shouldPlay && left.empty())
                return;
            if (shouldPlay && stoppedAtEnd)
                position = 0.0;
            if (shouldPlay)
                stoppedAtEnd = false;
            playing = shouldPlay;
        }

        void setLoop(bool shouldLoop) noexcept { loop = shouldLoop; }

        void seekNormalised(double proportion) noexcept
        {
            position = std::clamp(std::isfinite(proportion) ? proportion : 0.0, 0.0, 1.0) * static_cast<double>(left.size());
            stoppedAtEnd = false;
        }

        bool   isPlaying() const noexcept { return playing; }
        double positionSeconds() const noexcept { return position / sourceRate; }
        double durationSeconds() const noexcept { return static_cast<double>(left.size()) / sourceRate; }

        // 曲の終わりで止まったら、次に呼ばれたとき一度だけ true
        bool consumeStoppedAtEnd() noexcept { return std::exchange(endReached, false); }

        void render(float* outL, float* outR, int numSamples) noexcept
        {
            const auto length = left.size();
            for (int i = 0; i < numSamples; ++i)
            {
                if (playing && position >= static_cast<double>(length))
                {
                    if (loop)
                        position = 0.0;
                    else
                    {
                        playing = false;
                        stoppedAtEnd = endReached = true;
                    }
                }
                if (! playing)
                {
                    outL[i] = outR[i] = 0.0f;
                    continue;
                }

                const auto index = static_cast<size_t>(position);
                const auto next = index + 1 < length ? index + 1 : (loop ? 0 : index);
                const auto fraction = static_cast<float>(position - static_cast<double>(index));
                outL[i] = left[index]  + (left[next]  - left[index])  * fraction;
                outR[i] = right[index] + (right[next] - right[index]) * fraction;
                position += sourceRate / outputRate;
            }
        }

    private:
        std::vector<float> left, right;
        double outputRate = 48000.0, sourceRate = 48000.0;
        double position = 0.0; // 音源のサンプル単位
        bool playing = false, loop = true;
        bool stoppedAtEnd = false; // 次の再生は頭から
        bool endReached = false;   // まだ画面に知らせていない
    };
} // namespace zs_wasm
