// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "Gate.h"

#include <algorithm>
#include <cmath>

namespace zg::dsp {

namespace {

constexpr float kFloorDb = -120.0f;

float finiteOr(float v, float fallback) noexcept
{
    return std::isfinite(v) ? v : fallback;
}

float clampFinite(float v, float lo, float hi, float fallback) noexcept
{
    return std::clamp(finiteOr(v, fallback), lo, hi);
}

double dbToGain(double db) noexcept
{
    return std::pow(10.0, db / 20.0);
}

double gainToDb(double gain) noexcept
{
    return gain > 1.0e-6 ? 20.0 * std::log10(gain) : static_cast<double>(kFloorDb);
}

double smoothingCoeff(float ms, double sampleRate) noexcept
{
    return std::exp(-1.0 / (static_cast<double>(ms) * 0.001 * sampleRate));
}

// 値が変わったときだけ true（processBlock ごとに同じ値で呼ばれるので、係数の計算を省く）
bool assignIfChanged(float& slot, float value) noexcept
{
    const bool changed = slot < value || slot > value;
    slot = value;
    return changed;
}

} // namespace

void Gate::prepare(double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    bucketSize = std::max(1, static_cast<int>(std::ceil(kPeakWindowSeconds * sampleRate / kNumBuckets)));
    updateThresholds();
    updateTimes();
    reset();
}

void Gate::reset() noexcept
{
    buckets.fill(0.0f);
    bucketIndex = 0;
    bucketFill  = 0;
    bucketPeak  = 0.0f;
    level       = 0.0f;
    levelDb     = kFloorDb;
    active       = false;
    quietSamples = 0;
    activePeakDb = kFloorDb;
    started      = false; // 始まりのリダクションは、パラメータが揃った最初の process で決める
    drySamples   = 0;
}

void Gate::continueFromDry() noexcept
{
    drySamples = bucketSize * kNumBuckets;
}

void Gate::setMode(Mode newMode) noexcept
{
    if (newMode == mode)
        return;
    mode = newMode;
    updateTimes();
}

void Gate::setThresholdDb(float db) noexcept
{
    if (assignIfChanged(thresholdDb, clampFinite(db, kThresholdOffDb, 0.0f, kThresholdOffDb)))
        updateThresholds();
}

void Gate::setHysteresisDb(float db) noexcept
{
    if (assignIfChanged(hysteresisDb, clampFinite(db, 0.0f, 24.0f, 6.0f)))
        updateThresholds();
}

void Gate::setRatio(float newRatio) noexcept { ratio = clampFinite(newRatio, 1.0f, 100.0f, 1.0f); }
void Gate::setRangeDb(float db) noexcept     { maxReduction = -clampFinite(db, -80.0f, 0.0f, 0.0f); }
void Gate::setKneeDb(float db) noexcept      { kneeDb = clampFinite(db, 0.0f, 24.0f, 6.0f); }

void Gate::setAttackMs(float ms) noexcept
{
    if (assignIfChanged(attackMs, clampFinite(ms, 0.01f, 500.0f, 1.0f)))
        updateTimes();
}

void Gate::setHoldMs(float ms) noexcept
{
    if (assignIfChanged(holdMs, clampFinite(ms, 1.0f, 2000.0f, 50.0f)))
        updateTimes();
}

void Gate::setReleaseMs(float ms) noexcept
{
    if (assignIfChanged(releaseMs, clampFinite(ms, 1.0f, 4000.0f, 100.0f)))
        updateTimes();
}

void Gate::updateThresholds() noexcept
{
    onLevel  = static_cast<float>(dbToGain(thresholdDb));
    offLevel = static_cast<float>(dbToGain(thresholdDb - hysteresisDb));
}

void Gate::updateTimes() noexcept
{
    attackCoeff  = smoothingCoeff(attackMs, sampleRate);
    releaseCoeff = smoothingCoeff(releaseMs, sampleRate);
    holdSamples  = static_cast<int>(std::lround(static_cast<double>(holdMs) * 0.001 * sampleRate));
}

void Gate::pushDetector(float absSample) noexcept
{
    const float previous = level;
    bucketPeak = std::max(bucketPeak, absSample);
    level      = std::max(level, absSample);
    if (++bucketFill >= bucketSize)
    {
        buckets[static_cast<size_t>(bucketIndex)] = bucketPeak;
        bucketIndex = (bucketIndex + 1) % kNumBuckets;
        bucketFill  = 0;
        bucketPeak  = 0.0f;
        level       = *std::max_element(buckets.begin(), buckets.end());
    }
    if (level < previous || level > previous)
        levelDb = static_cast<float>(gainToDb(level));

    // ホールドは窓の長さを足さずに、最後に届いたサンプルから数える
    if (absSample >= offLevel)
        quietSamples = 0;
    else if (quietSamples < holdSamples)
        ++quietSamples;
}

float Gate::reductionForDistance(float distanceDb) const noexcept
{
    if (distanceDb <= 0.0f)
        return 0.0f;
    const float slope = ratio - 1.0f;
    const float reduction = distanceDb < kneeDb ? slope * distanceDb * distanceDb / (2.0f * kneeDb)
                                                : slope * (distanceDb - 0.5f * kneeDb);
    return std::min(reduction, maxReduction);
}

float Gate::updateTargetDb() noexcept
{
    if (level >= onLevel)
        active = true;
    else if (active && level < offLevel && quietSamples >= holdSamples)
        active = false;

    if (mode == Mode::Gate)
    {
        activePeakDb = kFloorDb;
        const bool waiting = drySamples > 0;
        if (waiting)
            --drySamples;
        return active || waiting ? 0.0f : reductionForDistance(thresholdDb - levelDb);
    }

    // 量ではなくレベルを保つ。鳴っている間に Ratio や Range を動かしても、すぐ反映される
    activePeakDb = active ? std::max(activePeakDb, levelDb) : kFloorDb;
    return reductionForDistance(activePeakDb - thresholdDb);
}

void Gate::moveTowards(double targetDb) noexcept
{
    if (targetDb > reductionDb)
    {
        const double coeff = mode == Mode::Gate ? releaseCoeff : attackCoeff;
        reductionDb = targetDb + (reductionDb - targetDb) * coeff;
        if (targetDb - reductionDb < 1.0e-4)
            reductionDb = targetDb;
        gain = dbToGain(-reductionDb);
        return;
    }
    if (! (targetDb < reductionDb))
        return;

    if (targetDb < lastTargetDb || targetDb > lastTargetDb)
    {
        lastTargetDb   = targetDb;
        lastTargetGain = dbToGain(-targetDb);
    }
    const double coeff = mode == Mode::Gate ? attackCoeff : releaseCoeff;
    gain = lastTargetGain + (gain - lastTargetGain) * coeff;
    // 開き切ったら、ちょうど 1 にする（原音のまま通す）
    const bool arrived = lastTargetGain - gain < 1.0e-5 * lastTargetGain;
    if (arrived)
        gain = lastTargetGain;
    reductionDb = arrived ? targetDb : -gainToDb(gain);
}

float Gate::process(const float* detectL, const float* detectR, float* gainOut, int numSamples) noexcept
{
    const bool off = detectL == nullptr || thresholdDb <= kThresholdOffDb;
    if (! started)
    {
        started = true;
        const bool untouched = off || mode == Mode::Duck || drySamples > 0;
        reductionDb = untouched ? 0.0 : static_cast<double>(reductionForDistance(thresholdDb - kFloorDb));
        gain = dbToGain(-reductionDb);
    }

    float minGain = 1.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float sample = detectL == nullptr ? 0.0f : std::max(std::fabs(detectL[i]), std::fabs(detectR[i]));
        pushDetector(finiteOr(sample, 0.0f));
        const float targetDb = updateTargetDb();
        moveTowards(off ? 0.0 : static_cast<double>(targetDb));
        gainOut[i] = static_cast<float>(gain);
        minGain = std::min(minGain, gainOut[i]);
    }
    return minGain;
}

} // namespace zg::dsp
