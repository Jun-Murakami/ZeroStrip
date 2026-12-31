// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "util/WebViewStartupMonitor.h"
#include <memory>
#include <optional>
#include <vector>

class ZeroStripAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    // 4 製品のうちいちばん大きい ZeroEQ の画面（最小 640 x 380、既定 760 x 540。最小の高さは ZeroGate と ZeroLimit の 400）に、
    //  スロットのカードの高さを足す。WebUI の App.tsx と揃える
    static constexpr int kStripCardHeight = 72;
    static constexpr int kMinWidth      = 640;
    static constexpr int kMinHeight     = 400 + kStripCardHeight;
    static constexpr int kDefaultWidth  = 760;
    static constexpr int kDefaultHeight = 540 + kStripCardHeight;
    static constexpr int kMaxWidth  = 2560;
    static constexpr int kMaxHeight = 1440;

    explicit ZeroStripAudioProcessorEditor(ZeroStripAudioProcessor&);
    ~ZeroStripAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void setScaleFactor(float newScale) override;

private:
    void timerCallback() override;

    // スマホリモート（JmRemote）: Remote ボタンの表示と、スマホの Identify による枠の点滅。
    void updateRemoteUi();
    static juce::var remoteInfoToVar(const ZeroStripAudioProcessor::RemoteInfo& info);
    int remoteStatusTick { 0 };
    // WebUI が Remote の状態を一度でも問い合わせたら true（それまでは Identify の点滅を取っておく。
    //  Identify で DAW がこの画面を開いた直後は、まだページの読み込み中で合図が届かないため）
    bool remoteUiReady { false };
    ZeroStripAudioProcessor::RemoteInfo lastRemoteInfo;

    using Resource = juce::WebBrowserComponent::Resource;
    std::optional<Resource> getResource(const juce::String& url) const;

    void handleSystemAction(const juce::Array<juce::var>& args,
                            juce::WebBrowserComponent::NativeFunctionCompletion completion);

    ZeroStripAudioProcessor& audioProcessor;

    // スロットの操作（差し替え・並べ替えなど）。引数は strip_action の説明を参照
    juce::var handleStripAction(const juce::Array<juce::var>& args);

    // 画面で開いているスロットのユニットだけ、メーター・波形・スペクトラムを動かして送る
    void updateViewedUnit();
    void emitDynamicsMeters(const zs::EffectUnit& unit);
    void emitEqMeters(const zs::EffectUnit& unit);
    void emitWaveform(zs::EffectUnit& unit);
    void emitSpectrum(const zs::EffectUnit& unit);
    void emitVu();
    int viewedUnit { zs::kNoUnit };
    juce::uint32 lastPreSpectrumGeneration { 0 }, lastPostSpectrumGeneration { 0 };

    // 全パラメータと WebUI の橋渡し。数が多いので、種類ごとに自動で作る（bool → Toggle、選択肢 → ComboBox、
    //  それ以外 → Slider。名前はパラメータの ID）。webView より先に作り、後に壊すこと
    class ParameterRelays
    {
    public:
        explicit ParameterRelays(juce::AudioProcessor& processor);
        juce::WebBrowserComponent::Options addTo(juce::WebBrowserComponent::Options options) const;

    private:
        template <typename Relay, typename Attachment>
        struct Bound
        {
            template <typename Parameter>
            Bound(Parameter& parameter) : relay(parameter.paramID), attachment(parameter, relay, nullptr) {}
            Relay relay;
            Attachment attachment;
        };
        std::vector<std::unique_ptr<Bound<juce::WebSliderRelay, juce::WebSliderParameterAttachment>>> sliders;
        std::vector<std::unique_ptr<Bound<juce::WebToggleButtonRelay, juce::WebToggleButtonParameterAttachment>>> toggles;
        std::vector<std::unique_ptr<Bound<juce::WebComboBoxRelay, juce::WebComboBoxParameterAttachment>>> choices;
    };
    ParameterRelays parameterRelays;

    juce::WebControlParameterIndexReceiver controlParameterIndexReceiver;

    struct WebViewLifetimeGuard : public juce::WebViewLifetimeListener
    {
        std::atomic<bool> constructed{ false };
        void webViewConstructed(juce::WebBrowserComponent*) override { constructed.store(true, std::memory_order_release); }
        void webViewDestructed(juce::WebBrowserComponent*) override  { constructed.store(false, std::memory_order_release); }
        bool isConstructed() const { return constructed.load(std::memory_order_acquire); }
    } webViewLifetimeGuard;

    // UI が出ないときに原因と対処を表示する。webView の破棄中にも getResource() から使うので手前に置く。
    std::unique_ptr<wvdiag::WebViewStartupMonitor> startupMonitor;

    juce::WebBrowserComponent webView;

    bool useLocalDevServer = false;

    std::unique_ptr<juce::ResizableCornerComponent> resizer;
    juce::ComponentBoundsConstrainer resizerConstraints;

    // WebView 内のリサイズハンドルからの resizeTo を最後に処理した時刻（ms）。
    //  直近 kResizeQuietMs 以内は 60Hz の meter/waveform 送出を止め、
    //  メッセージスレッド／JS スレッドをリサイズの往復処理に明け渡す。
    juce::uint32 lastHandleResizeMs = 0;
    static constexpr juce::uint32 kResizeQuietMs = 160;

    // ホストの窓が動いた・大きさが変わった時刻（ZeroEQ と同じく、その間は送出を止める）
    void updatePeerBoundsActivity(juce::uint32 nowMs);
    bool haveLastPeerBounds { false };
    juce::Rectangle<int> lastPeerBounds;
    juce::uint32 lastPeerBoundsChangeMs { 0 };
    static constexpr juce::uint32 kPeerBoundsQuietMs = 220;

    // --- Linux 限定のウィンドウ制御（[[linux-dpi-resize-scaling]] と同方針）---
    //  Bitwig 等はホスト枠ドラッグをプラグインへ転送しないため、Linux では枠リサイズを無効化し
    //  （setResizable(false)）、自前ハンドル（window_action.resizeTo→setSize→host request_resize）
    //  のみ許可する。高頻度リサイズで取り残された黒残り/見切れは、ホストの echo 待ち（バック
    //  プレッシャ）と落ち着き後の 1px ジグル再同期で収束させる。Windows/macOS は従来どおり。
    void applyWindowResize(int targetW, int targetH,
                           juce::WebBrowserComponent::NativeFunctionCompletion completion);
    void applyDisplayScale();
    void resolveResizeAck();
    bool   resizeAckPending { false };
    bool   resizeSelfDriven { false };
    juce::uint32 resizeAckStartMs { 0 };
    juce::WebBrowserComponent::NativeFunctionCompletion pendingResizeCompletion;
    juce::uint32 lastResizeActivityMs { 0 };
    bool   settleReconcileDone { true };
    bool   resyncStep2Pending { false };
    int    resyncTargetW { 0 };
    int    resyncTargetH { 0 };
    // CSS px → 論理 px の換算比率（resizeBegin/apply_layout で確定し resizeTo/初期サイズに適用）。
    //  分数スケーリング環境でハンドル(CSS px)とウィンドウ(論理px)、初期サイズのズレを防ぐ（MixCompare 方式）。
    double webResizeRatioW { 1.0 };
    double webResizeRatioH { 1.0 };
    double lastWebViewDpr { -1.0 }; // WebUI が apply_layout で報告する devicePixelRatio（真のディスプレイ倍率）
    // APVTS state の保存サイズ（editorWidth/editorHeight）から復元したか。
    //  復元した場合、apply_layout の初回 ×ratio リサイズで保存値（論理px）を上書きしない（二重適用防止）。
    bool   restoredFromSavedSize { false };
    int    designTargetW { kDefaultWidth };
    int    designTargetH { kDefaultHeight };

    std::atomic<bool> isShuttingDown{ false };

#if defined(JUCE_WINDOWS)
    double lastHwndScaleFactor { 0.0 };
    int    lastHwndDpi         { 0 };
    void   pollAndMaybeNotifyDpiChange();
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ZeroStripAudioProcessorEditor)
};
