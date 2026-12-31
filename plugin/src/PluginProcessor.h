// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "ParameterIDs.h"
#include "SlotEditor.h"
#include "StripChain.h"
#include "effects/EffectUnit.h"
#include "util/BypassSwitch.h"
#include "vu/VuMeter.h"

#if ZEROSTRIP_ENABLE_REMOTE
 #include "remote/ZeroStripRemote.h"
#endif

// ZeroGate / ZeroComp / ZeroEQ / ZeroLimit を、5 つのスロットに好きな順で差し込むチャンネルストリップ。
//  入力 → スロット 1..5 → 出力ゲイン → 全体のバイパス → VU メーター → 出力
class ZeroStripAudioProcessor : public juce::AudioProcessor
{
public:
    ZeroStripAudioProcessor();
    ~ZeroStripAudioProcessor() override;

    const juce::String getName() const override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const juce::AudioProcessor::BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool hasEditor() const override;
    juce::AudioProcessorEditor* createEditor() override;

    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int) override;
    const juce::String getProgramName(int) override;
    void changeProgramName(int, const juce::String&) override;
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    void updateTrackProperties(const TrackProperties& properties) override;
    // DAW のバイパスとスマホのバイパスボタンが、同じ BYPASS パラメータを動かすようにする
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorValueTreeState& getState() { return parameters; }

    // スロットの中身を変える操作（メッセージスレッド）
    zs::SlotEditor& getSlots() { return slots; }
    // unit は 0..kNumUnits-1
    zs::EffectUnit& getUnit(int unit) { return *units[static_cast<size_t>(unit)]; }
    // slot に差さっているユニット。空なら nullptr
    zs::EffectUnit* getUnitInSlot(int slot);

    // 出力段の VU メーター。TinyVU と同じ検出（針の動きは画面側）
    struct VuLevels
    {
        std::array<float, 2> db { -120.0f, -120.0f };
        int numChannels = 2;
    };
    VuLevels getVuLevels() const noexcept;

    // スマホリモート（JmRemote）。リモート機能なしのビルドでも Editor が同じ API で扱えるようにする。
    struct RemoteInfo
    {
        bool available = false; // このビルドにリモート機能が入っているか（ZEROSTRIP_ENABLE_REMOTE）
        bool enabled = false;   // 利用者が OFF にしていない（JmRemote Hub が動いていれば自動でつながる）
        bool running = false;   // ハブを見つけて接続処理が動いている
        bool connected = false; // ハブに登録済み
        juce::String status { "Off" };
    };
    RemoteInfo getRemoteInfo() const;
    // Editor の Remote ボタン（メッセージスレッド）
    void setRemoteEnabled(bool enabled);
    // スマホで Identify が押されたら一度だけ true（Editor が枠を点滅させる）
    bool consumeRemoteIdentifyRequest();
#if ZEROSTRIP_ENABLE_REMOTE
    // スマホの Identify でエディタが閉じていたら、DAW に開くよう頼む（VST3。CLAP は接続部品が直接頼む）
    juce::VST3ClientExtensions* getVST3ClientExtensions() override;
#endif
    // JmRemote Hub が動いているか（ユーザー専用の hub.json を読むだけ）。Remote ボタンを押したときに使う
    bool isRemoteHubRunning() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static bool isSaved(const juce::String& parameterId);
    float outputGainTarget() const;

    juce::AudioProcessorValueTreeState parameters;
    std::atomic<float>& bypass;
    std::atomic<float>& outputGain;

    std::vector<std::unique_ptr<zs::EffectUnit>> units;
    zs::SlotEditor slots;

    // ここから下は audio thread だけ（prepareToPlay を除く）
    zs::StripChain chain;
    zs::SlotLayout currentLayout {};
    juce::LinearSmoothedValue<float> outputGainLinear { 1.0f };
    audioutil::BypassSwitch bypassSwitch;
    std::array<tv::dsp::VuMeter, 2> vuMeters;
    std::atomic<int> numVuChannels { 2 };

#if ZEROSTRIP_ENABLE_REMOTE
    // 最後に宣言し、デストラクタの最初に破棄する（通信スレッドを止めてから他のメンバーが消えるように）
    std::unique_ptr<jmremote::JuceRemoteSession> remote;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ZeroStripAudioProcessor)
};
