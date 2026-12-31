// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "ParameterIDs.h"
#include "Version.h"

// CMake 未構成時（IntelliSense/分岐切替直後など、生成済み Version.h が include パスに無い状態）でも
//  コンパイル・解析が通るようフォールバックを定義する。実ビルドでは Version.h の値が優先される。
#ifndef ZEROSTRIP_VERSION_STRING
 #define ZEROSTRIP_VERSION_STRING "0.0.0-dev"
#endif
#include "KeyEventForwarder.h"
#include "util/DiagnosticLog.h"

#include <array>
#include <unordered_map>
#include <cmath>

#if defined(JUCE_WINDOWS)
 #include <windows.h>
#endif

#if __has_include(<WebViewFiles.h>)
#include <WebViewFiles.h>
#endif

#ifndef LOCAL_DEV_SERVER_ADDRESS
#define LOCAL_DEV_SERVER_ADDRESS "http://127.0.0.1:5173"
#endif

namespace {

[[maybe_unused]] std::vector<std::byte> streamToVector(juce::InputStream& stream)
{
    const auto sizeInBytes = static_cast<size_t>(stream.getTotalLength());
    std::vector<std::byte> result(sizeInBytes);
    stream.setPosition(0);
    [[maybe_unused]] const auto bytesRead = stream.read(result.data(), result.size());
    jassert(static_cast<size_t>(bytesRead) == sizeInBytes);
    return result;
}

#if !ZEROSTRIP_DEV_MODE && __has_include(<WebViewFiles.h>)
static const char* getMimeForExtension(const juce::String& extension)
{
    static const std::unordered_map<juce::String, const char*> mimeMap = {
        {{"htm"},   "text/html"},
        {{"html"},  "text/html"},
        {{"txt"},   "text/plain"},
        {{"jpg"},   "image/jpeg"},
        {{"jpeg"},  "image/jpeg"},
        {{"svg"},   "image/svg+xml"},
        {{"ico"},   "image/vnd.microsoft.icon"},
        {{"json"},  "application/json"},
        {{"png"},   "image/png"},
        {{"css"},   "text/css"},
        {{"map"},   "application/json"},
        {{"js"},    "text/javascript"},
        {{"woff2"}, "font/woff2"}};

    if (const auto it = mimeMap.find(extension.toLowerCase()); it != mimeMap.end())
        return it->second;

    jassertfalse;
    return "";
}

#ifndef ZIPPED_FILES_PREFIX
#error "You must provide the prefix of zipped web UI files' paths via ZIPPED_FILES_PREFIX compile definition"
#endif

std::vector<std::byte> getWebViewFileAsBytes(const juce::String& filepath)
{
    juce::MemoryInputStream zipStream{ webview_files::webview_files_zip,
                                       webview_files::webview_files_zipSize,
                                       false };
    juce::ZipFile zipFile{ zipStream };

    const auto fullPath = ZIPPED_FILES_PREFIX + filepath;
    if (auto* zipEntry = zipFile.getEntry(fullPath))
    {
        const std::unique_ptr<juce::InputStream> entryStream{ zipFile.createStreamForEntry(*zipEntry) };
        if (entryStream == nullptr) { jassertfalse; return {}; }
        return streamToVector(*entryStream);
    }
    return {};
}
#else
[[maybe_unused]] static std::vector<std::byte> getWebViewFileAsBytes(const juce::String& filepath)
{
    juce::ignoreUnused(filepath);
    return {};
}
#endif

#if defined(JUCE_WINDOWS)
// HWND 基準の DPI を取得し、スケール係数へ変換。
//  - Per-Monitor V2 に対応するため GetDpiForWindow を優先。
//  - 取得失敗時は GetDpiForMonitor にフォールバック。
static void queryWindowDpi(HWND hwnd, int& outDpi, double& outScale)
{
    outDpi = 0;
    outScale = 1.0;
    if (hwnd == nullptr) return;

    HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr)
    {
        using GetDpiForWindowFn = UINT (WINAPI*)(HWND);
        auto pGetDpiForWindow = reinterpret_cast<GetDpiForWindowFn>(::GetProcAddress(user32, "GetDpiForWindow"));
        if (pGetDpiForWindow != nullptr)
        {
            const UINT dpi = pGetDpiForWindow(hwnd);
            if (dpi != 0)
            {
                outDpi = static_cast<int>(dpi);
                outScale = static_cast<double>(dpi) / 96.0;
                return;
            }
        }
    }

    HMODULE shcore = ::LoadLibraryW(L"Shcore.dll");
    if (shcore != nullptr)
    {
        using GetDpiForMonitorFn = HRESULT (WINAPI*)(HMONITOR, int, UINT*, UINT*);
        auto pGetDpiForMonitor = reinterpret_cast<GetDpiForMonitorFn>(::GetProcAddress(shcore, "GetDpiForMonitor"));
        if (pGetDpiForMonitor != nullptr)
        {
            HMONITOR mon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            UINT dpiX = 0, dpiY = 0;
            if (SUCCEEDED(pGetDpiForMonitor(mon, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY)))
            {
                outDpi = static_cast<int>(dpiX);
                outScale = static_cast<double>(dpiX) / 96.0;
            }
        }
        ::FreeLibrary(shcore);
    }
}
#endif

} // namespace

//==============================================================================

ZeroStripAudioProcessorEditor::ParameterRelays::ParameterRelays(juce::AudioProcessor& processor)
{
    for (auto* parameter : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        if (ranged == nullptr)
            continue;
        if (dynamic_cast<juce::AudioParameterBool*>(ranged) != nullptr)
            toggles.push_back(std::make_unique<typename decltype(toggles)::value_type::element_type>(*ranged));
        else if (dynamic_cast<juce::AudioParameterChoice*>(ranged) != nullptr)
            choices.push_back(std::make_unique<typename decltype(choices)::value_type::element_type>(*ranged));
        else
            sliders.push_back(std::make_unique<typename decltype(sliders)::value_type::element_type>(*ranged));
    }
}

juce::WebBrowserComponent::Options
ZeroStripAudioProcessorEditor::ParameterRelays::addTo(juce::WebBrowserComponent::Options options) const
{
    for (const auto& bound : sliders) options = options.withOptionsFrom(bound->relay);
    for (const auto& bound : toggles) options = options.withOptionsFrom(bound->relay);
    for (const auto& bound : choices) options = options.withOptionsFrom(bound->relay);
    return options;
}

ZeroStripAudioProcessorEditor::ZeroStripAudioProcessorEditor(ZeroStripAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      parameterRelays(p),
      webView{ parameterRelays.addTo(
          // ProTools Windows 等、DPI 非対応ホストで WebView2 の自動スケーリングを抑止する
          juce::WebBrowserComponent::Options{}
              .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
              .withWinWebView2Options(
                  juce::WebBrowserComponent::Options::WinWebView2{}
                      .withBackgroundColour(juce::Colour(0xFF606F77))
                      .withUserDataFolder(juce::File::getSpecialLocation(
                          juce::File::SpecialLocationType::tempDirectory)))
              .withWebViewLifetimeListener(&webViewLifetimeGuard)
              .withNativeIntegrationEnabled()
              .withInitialisationData("vendor", "ZeroStrip")
              .withInitialisationData("pluginName", "ZeroStrip")
              .withInitialisationData("pluginVersion", ZEROSTRIP_VERSION_STRING)
              .withOptionsFrom(controlParameterIndexReceiver)
              .withNativeFunction(
                  juce::Identifier{"system_action"},
                  [this](const juce::Array<juce::var>& args,
                         juce::WebBrowserComponent::NativeFunctionCompletion completion)
                  { handleSystemAction(args, std::move(completion)); })
              // スロットの操作
              // - 引数: "insert", slot, 種類（0 = Gate / 1 = Comp / 2 = EQ / 3 = Limit / -1 = 空） / "move", from, to
              // - 戻り値: 変わった後の SLOT_1..5 の値（届いた時点で、各パラメータの変化も送り終わっている）
              .withNativeFunction(
                  juce::Identifier{"strip_action"},
                  [this](const juce::Array<juce::var>& args,
                         juce::WebBrowserComponent::NativeFunctionCompletion completion)
                  { completion(handleStripAction(args)); })
              .withNativeFunction(
                  juce::Identifier{"window_action"},
                  [this](const juce::Array<juce::var>& args,
                         juce::WebBrowserComponent::NativeFunctionCompletion completion)
                  {
                      // setSize は constrainer を経由しないため、ここで自前クランプする
                      auto clampW = [](int w) { return juce::jlimit(kMinWidth,  kMaxWidth,  w); };
                      auto clampH = [](int h) { return juce::jlimit(kMinHeight, kMaxHeight, h); };

                      if (args.size() > 0)
                      {
                          const auto action = args[0].toString();
                          // ドラッグ開始時に CSS px → 論理 px の換算比率を 1 回だけ確定（MixCompare 方式）。
                          if (action == "resizeBegin" && args.size() >= 3)
                          {
                              const double cssW = static_cast<double>(args[1]);
                              const double cssH = static_cast<double>(args[2]);
                              webResizeRatioW = (cssW > 0.0) ? static_cast<double>(getWidth())  / cssW : 1.0;
                              webResizeRatioH = (cssH > 0.0) ? static_cast<double>(getHeight()) / cssH : 1.0;
                              completion(juce::var{ true });
                              return;
                          }
                          // WebUI 読込時。ratio を確定し、初回だけ初期サイズを「設計 CSS px × ratio」に合わせる。
                          if (action == "apply_layout" && args.size() >= 3)
                          {
                              const double cssW = static_cast<double>(args[1]);
                              const double cssH = static_cast<double>(args[2]);
                              webResizeRatioW = (cssW > 0.0) ? static_cast<double>(getWidth())  / cssW : 1.0;
                              webResizeRatioH = (cssH > 0.0) ? static_cast<double>(getHeight()) / cssH : 1.0;
                              // 真のディスプレイ倍率 webViewDpr(= args[3] の devicePixelRatio)を確定し、
                              //  applyDisplayScale で Linux 埋め込み時のウィンドウ物理サイズを補正する。
                              lastWebViewDpr = (args.size() >= 4) ? static_cast<double>(args[3]) : -1.0;
                              applyDisplayScale();
                              completion(juce::var{ true });
                              return;
                          }
                          if (action == "resizeTo" && args.size() >= 3)
                          {
                              lastHandleResizeMs = juce::Time::getMillisecondCounter();
                              // args は CSS px。CSS(設計)空間でクランプ → 固定比率を掛けて論理 px へ。
                              const int cssW = clampW(juce::roundToInt((double) args[1]));
                              const int cssH = clampH(juce::roundToInt((double) args[2]));
                              applyWindowResize(juce::roundToInt(cssW * webResizeRatioW),
                                                juce::roundToInt(cssH * webResizeRatioH),
                                                std::move(completion));
                              return;
                          }
                          if (action == "resizeBy" && args.size() >= 3)
                          {
                              lastHandleResizeMs = juce::Time::getMillisecondCounter();
                              const int dw = juce::roundToInt((double) args[1]);
                              const int dh = juce::roundToInt((double) args[2]);
                              setSize(clampW(getWidth() + dw), clampH(getHeight() + dh));
                              completion(juce::var{ true });
                              return;
                          }
                      }
                      completion(juce::var{ false });
                  })
              // スマホリモート（JmRemote）
              // - 引数: "status"（既定） / "toggle" / "set", <bool> / "check_hub"（hubRunning も返す。Remote ボタンを押したとき）
              // - 戻り値: { available, enabled, running, connected, status }。変化は "remoteStatus" イベントでも届く
              .withNativeFunction(
                  juce::Identifier{"remote_action"},
                  [this](const juce::Array<juce::var>& args,
                         juce::WebBrowserComponent::NativeFunctionCompletion completion)
                  {
                      remoteUiReady = true;
                      const juce::String action = (args.size() >= 1) ? args[0].toString() : juce::String{"status"};
                      if (action == "toggle")
                          audioProcessor.setRemoteEnabled(!audioProcessor.getRemoteInfo().enabled);
                      else if (action == "set" && args.size() >= 2)
                          audioProcessor.setRemoteEnabled(static_cast<bool>(args[1]));
                      auto result = remoteInfoToVar(audioProcessor.getRemoteInfo());
                      if (action == "check_hub")
                          result.getDynamicObject()->setProperty("hubRunning", audioProcessor.isRemoteHubRunning());
                      completion(result);
                  })
              .withNativeFunction(
                  juce::Identifier{"open_url"},
                  [](const juce::Array<juce::var>& args,
                     juce::WebBrowserComponent::NativeFunctionCompletion completion)
                  {
                      if (args.size() > 0)
                      {
                          const auto url = args[0].toString();
                          juce::URL(url).launchInDefaultBrowser();
                      }
                      completion(juce::var{ true });
                  })
              .withResourceProvider([this](const juce::String& url) { return getResource(url); })) }
{
   #if ZEROSTRIP_DEV_MODE
    useLocalDevServer = true;
   #else
    useLocalDevServer = false;
   #endif

    addAndMakeVisible(webView);

    // 編集サイズの永続化。ホストのウィンドウサイズ記憶はフォーマット/ホスト依存で不安定
    //  （VST3 on Bitwig、Cubase Mac、Pro Tools、Logic、Linux 等で復元されない/丸められる）。
    //  そこで TinyVU と同様に APVTS state へ editorWidth/editorHeight を自前保存し、
    //  ここで強制復元してホスト・フォーマット非依存にする。保存値は論理 px。
    const auto apvtsState = audioProcessor.getState().state;
    restoredFromSavedSize = apvtsState.hasProperty("editorWidth") && apvtsState.hasProperty("editorHeight");
    const int savedW = static_cast<int>(apvtsState.getProperty("editorWidth",  kDefaultWidth));
    const int savedH = static_cast<int>(apvtsState.getProperty("editorHeight", kDefaultHeight));
    const int restoreW = juce::jlimit(kMinWidth,  kMaxWidth,  savedW);
    const int restoreH = juce::jlimit(kMinHeight, kMaxHeight, savedH);

    // 設計サイズ（CSS px 相当）。apply_layout 初回に × ratio して論理 px へ直す（保存復元時は上書きしない）。
    designTargetW = kDefaultWidth;
    designTargetH = kDefaultHeight;
    setSize(restoreW, restoreH);

    // リサイズ可能に（プラグイン/スタンドアロン共通）
    //  - OS ウィンドウ四辺 / ResizableCornerComponent / WebUI オーバーレイ
    //    すべて同じ最小・最大サイズを適用（window_action 側のクランプもこの定数を参照）
    resizerConstraints.setSizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
#if JUCE_LINUX || JUCE_BSD
    // Linux: Bitwig 等はホスト枠ドラッグをプラグインへ転送せず、枠を広げても黒余白が増えるだけ
    //  なので「ユーザーによる枠リサイズは不可」とホストへ申告する（canResize/guiCanResize=false）。
    //  リサイズは自前 WebUI ハンドル経由のみ。setResizeLimits は min≠max で resizableByHost を
    //  true に戻すため使わず、独自 constrainer を設定して制限を管理する。
    setConstrainer(&resizerConstraints);
    setResizable(false, false);
#else
    setResizable(true, true);
    setResizeLimits(kMinWidth, kMinHeight, kMaxWidth, kMaxHeight);
#endif

    // リサイズグリッパー。WebView よりも前面に置き、WebUI 側の overlay から
    //   window_action.resizeTo を受けた時にも本体を正しく追従させる。
    resizer.reset(new juce::ResizableCornerComponent(this, &resizerConstraints));
    addAndMakeVisible(resizer.get());
    resizer->setAlwaysOnTop(true);

    // ホスト側の最小画面表示量
    if (auto* hostConstrainer = getConstrainer())
        hostConstrainer->setMinimumOnscreenAmounts(50, 50, 50, 50);

    if (useLocalDevServer)
        webView.goToURL(LOCAL_DEV_SERVER_ADDRESS);
    else
    {
        startupMonitor = std::make_unique<wvdiag::WebViewStartupMonitor>(
            *this, webView, ZEROSTRIP_PRODUCT_NAME, ZEROSTRIP_VERSION_STRING,
            wvdiag::DiagnosticLog::getLogDirectory(), &wvdiag::DiagnosticLog::log);
        webView.goToURL(juce::WebBrowserComponent::getResourceProviderRoot());
    }

    // 一部ホスト（Pro Tools AAX, Cubase など）はコンストラクタ中の setSize を無視したり、
    //  独自保存サイズで最初の resized() を呼ぶため、次のメッセージループで復元サイズへ強制復帰させる。
    juce::Component::SafePointer<ZeroStripAudioProcessorEditor> safeSelf { this };
    juce::MessageManager::callAsync([safeSelf, restoreW, restoreH]()
    {
        if (safeSelf == nullptr) return;
        if (safeSelf->getWidth() != restoreW || safeSelf->getHeight() != restoreH)
            safeSelf->setSize(restoreW, restoreH);
    });

    // 60Hz。メーター / 波形 / DPI ポーリングの駆動源。
    //  ディスプレイ vsync と合い、波形ラン描画が 30Hz より滑らかに見える。
    startTimerHz(60);
}

ZeroStripAudioProcessorEditor::~ZeroStripAudioProcessorEditor()
{
    isShuttingDown.store(true, std::memory_order_release);
    stopTimer();
    if (viewedUnit != zs::kNoUnit)
        audioProcessor.getUnit(viewedUnit).setViewed(zs::EffectUnit::Viewer::editor, false);

#if JUCE_LINUX || JUCE_BSD
    // 保留中のリサイズ ack completion は呼ばずに破棄（破棄中の WebView へのコールバックを避ける）。
    resizeAckPending = false;
    pendingResizeCompletion = {};
#endif

    // WebView を明示的に teardown してから破棄する。これをしないと Linux + NVIDIA で
    //  Standalone 終了時に WebKit/EGL のクリーンアップ順序が崩れ、libEGL_nvidia の atexit で
    //  SEGV する（JUCE 8.0.13 の外部サブプロセス化とあわせて確実にする。MixCompare と同じ手順）。
    if (webViewLifetimeGuard.isConstructed())
    {
        webView.goToURL("about:blank");
        webView.stop();
        webView.setVisible(false);
    }
    removeChildComponent(&webView);
}

void ZeroStripAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF606F77));
}

void ZeroStripAudioProcessorEditor::resized()
{
    webView.setBounds(getLocalBounds());
    if (resizer)
    {
        const int gripperSize = 24;
        resizer->setBounds(getWidth() - gripperSize, getHeight() - gripperSize, gripperSize, gripperSize);
        resizer->toFront(true);
    }

    // 編集サイズを APVTS state に保存し、次回オープン時にホスト保存値ではなくこの値で復元する。
    //  property 名は parameter ID と衝突しないため APVTS listener には影響しない。論理 px で保存。
    auto state = audioProcessor.getState().state;
    state.setProperty("editorWidth",  getWidth(),  nullptr);
    state.setProperty("editorHeight", getHeight(), nullptr);

#if JUCE_LINUX || JUCE_BSD
    // ホスト主導の resized()（= guiSetSize/onSize の echo）が着地したら保留 resizeTo を確定。
    //  自分の setSize 起因（resizeSelfDriven）はホスト確定ではないので無視する。
    if (resizeAckPending && !resizeSelfDriven)
        resolveResizeAck();
#endif
}

void ZeroStripAudioProcessorEditor::resolveResizeAck()
{
    if (!resizeAckPending)
        return;
    resizeAckPending = false;
    auto completion = std::move(pendingResizeCompletion);
    pendingResizeCompletion = {};
    if (completion)
        completion(juce::var{ true });
}

void ZeroStripAudioProcessorEditor::applyDisplayScale()
{
#if JUCE_LINUX || JUCE_BSD
    // ※ この transform 補正は Linux 専用。macOS(WKWebView)/Windows(WebView2) は Retina・高DPI を native に
    //   処理するため transform 不要。macOS では getPlatformScaleFactor() が Retina でも 1.0 を返す一方
    //   devicePixelRatio は 2.0 のため、無条件適用すると s=2.0 で窓が倍に膨らむ。Windows は両者一致で偶然
    //   s=1.0 に収束するだけ。将来の DPI 不一致事故も含め Linux/BSD 以外では一切走らせない。
    // 補正の目的は「WebView の CSS ビューポートを設計値へ一致させる」こと。WebView 物理px = 設計CSS × T ×
    //  peerScale、CSS ビューポート = 物理px / webViewDpr。一致解は wrapperType に依らず T = webViewDpr / peerScale。
    //  peerScale = getPlatformScaleFactor() は「OS/JUCE が既にウィンドウを何倍に物理拡大したか」の権威値
    //  （Linux は display->scale / globalScale）なので、この 1 式で「OS 拡大済み(peerScale==webViewDpr)→T=1.0」
    //  「OS 未拡大(peerScale=1.0,webViewDpr=2.0)→T=2.0」の双方が成立し二重拡大も自動回避される。
    //  かつて Standalone を setTransform({}) で除外していたが、KDE/Wayland(XWayland) では JUCE の display->scale が
    //  gsettings(scaling-factor=1) を拾って 1.0 になる一方 WebKitGTK は GDK スケール 2 で webViewDpr=2.0 のため、
    //  transform 無しだと窓が小さく CSS ビューポートが潰れてレイアウトが崩れる。よって Standalone も同式を適用する
    //  （StandaloneFilterWindow の getSizeToContainEditor が editor->getTransform() を見て窓サイズを追従させる）。
    double peerScale = 1.0;
    if (auto* p = getPeer())
    {
        const double ps = p->getPlatformScaleFactor();
        if (ps > 0.0)
            peerScale = ps;
    }
    const float s = (lastWebViewDpr > 0.0) ? (float) (lastWebViewDpr / peerScale) : 1.0f;
    setTransform(juce::AffineTransform::scale(s));

    // transform を遅延/再適用すると resized() が自動発火せず WebView 子窓が取り残される（灰色余白）。
    //  settle 再同期ジグルを再武装して新 transform 下で webView.setBounds/guiRequestResize を再発火させる。
    settleReconcileDone = false;
    lastResizeActivityMs = juce::Time::getMillisecondCounter();
#endif
}

void ZeroStripAudioProcessorEditor::setScaleFactor(float /*newHostScale*/)
{
    applyDisplayScale();
}

void ZeroStripAudioProcessorEditor::applyWindowResize(
    int targetW, int targetH, juce::WebBrowserComponent::NativeFunctionCompletion completion)
{
#if JUCE_LINUX || JUCE_BSD
    // Linux 限定の「真のバックプレッシャ」: completion を即返さず、ホストが実際にリサイズし終える
    //  （resized() が再発火する）まで保留する。JS は往復1件ずつ送るようになり、高頻度送信で
    //  ホストがリクエストを取りこぼす齟齬（黒残り/見切れ）を防ぐ。
    resolveResizeAck();  // 以前の保留が残っていれば先に解決（安全策）
    // 再同期ジグルの 1px 戻しが残っていれば取り消す。残すと次の tick が、この要求を古いサイズで上書きする。
    resyncStep2Pending = false;
    lastResizeActivityMs = juce::Time::getMillisecondCounter();
    settleReconcileDone = false;

    if (getWidth() != targetW || getHeight() != targetH)
    {
        pendingResizeCompletion = std::move(completion);
        resizeAckPending = true;
        resizeAckStartMs = juce::Time::getMillisecondCounter();
        const juce::ScopedValueSetter<bool> selfDriven(resizeSelfDriven, true);
        setSize(targetW, targetH);
        // ホストが echo を返さない場合は timerCallback の安全タイムアウトで確定。
    }
    else
    {
        completion(juce::var{ true });  // サイズ不変なら往復不要
    }
#else
    // Windows / macOS: 従来どおり即時 setSize + 即完了。
    setSize(targetW, targetH);
    completion(juce::var{ true });
#endif
}

std::optional<ZeroStripAudioProcessorEditor::Resource>
ZeroStripAudioProcessorEditor::getResource(const juce::String& url) const
{
   #if ZEROSTRIP_DEV_MODE
    juce::ignoreUnused(url);
    return std::nullopt;
   #else
    if (startupMonitor != nullptr)
        startupMonitor->pageRequested(url);

    #if __has_include(<WebViewFiles.h>)
    const auto cleaned = url.startsWith("/") ? url.substring(1) : url;
    const auto resourcePath = cleaned.isEmpty() ? juce::String("index.html") : cleaned;
    const auto bytes = getWebViewFileAsBytes(resourcePath);
    if (bytes.empty())
        return std::nullopt;

    const auto extension = resourcePath.fromLastOccurrenceOf(".", false, false);
    return Resource{ std::move(bytes), juce::String(getMimeForExtension(extension)) };
    #else
    juce::ignoreUnused(url);
    return std::nullopt;
    #endif
   #endif
}

void ZeroStripAudioProcessorEditor::handleSystemAction(const juce::Array<juce::var>& args,
                                                      juce::WebBrowserComponent::NativeFunctionCompletion completion)
{
    if (args.size() > 0)
    {
        const auto action = args[0].toString();
        // 現状は "ready" を受けて状態を返すだけ。必要に応じて拡張。
        if (action == "ready")
        {
            if (startupMonitor != nullptr)
                startupMonitor->frontendReady();

            juce::DynamicObject::Ptr init{ new juce::DynamicObject{} };
            init->setProperty("pluginName", "ZeroStrip");
            init->setProperty("version", ZEROSTRIP_VERSION_STRING);
            completion(juce::var{ init.get() });
            return;
        }
        if (action == "forward_key_event" && args.size() >= 2)
        {
            const bool forwarded = zs::KeyEventForwarder::forwardKeyEventToHost(args[1], this);
            completion(juce::var{ forwarded });
            return;
        }
    }
    completion(juce::var{});
}

#if defined(JUCE_WINDOWS)
// HWND 基準の DPI をポーリングし、変化時に再レイアウトを強制する。
//  - JUCE の AudioProcessorEditor は DPI 変化時に自動で再レイアウトしないことがあり、
//    特にモニター間移動で WebView 領域が見切れる症状が出る。
//  - `setSize(w+1, h+1); setSize(w, h);` の 2 段でダミー変更 → 元サイズに戻し、
//    内部の resized() を強制発火させる（MixCompare と同じ手当て）。
void ZeroStripAudioProcessorEditor::pollAndMaybeNotifyDpiChange()
{
    auto* peer = getPeer();
    if (peer == nullptr) return;

    HWND hwnd = (HWND) peer->getNativeHandle();
    int dpi = 0;
    double scale = 1.0;
    queryWindowDpi(hwnd, dpi, scale);
    if (dpi <= 0) return;

    const bool scaleChanged = std::abs(lastHwndScaleFactor - scale) >= 0.01;
    const bool dpiChanged   = lastHwndDpi != dpi;
    if (! (scaleChanged || dpiChanged)) return;

    lastHwndScaleFactor = scale;
    lastHwndDpi = dpi;

    // WebUI にも通知（任意の CSS 調整に利用可能）
    juce::DynamicObject::Ptr payload{ new juce::DynamicObject{} };
    payload->setProperty("scale", scale);
    payload->setProperty("dpi", dpi);
    webView.emitEventIfBrowserIsVisible("dpiScaleChanged", payload.get());

    // 見切れ回避のために強制再レイアウト
    const int w = getWidth();
    const int h = getHeight();
    setSize(w + 1, h + 1);
    setSize(w, h);
}
#endif

void ZeroStripAudioProcessorEditor::timerCallback()
{
#if JUCE_LINUX || JUCE_BSD
    // リサイズ ack の安全タイムアウト: ホストが echo を返さない場合でも保留 completion を必ず
    //  解決し、JS のバックプレッシャがフリーズしないようにする（~45ms = 最低 ~22fps を保証）。
    if (resizeAckPending
        && (juce::Time::getMillisecondCounter() - resizeAckStartMs) > 45)
        resolveResizeAck();
#endif

    if (isShuttingDown.load(std::memory_order_acquire)) return;
    if (! webViewLifetimeGuard.isConstructed()) return;

    // ハンドルリサイズ中と、ホストの窓の移動・サイズ変化の直後は、meter/waveform/spectrum の
    // ネイティブ→JS 送出を一時停止する。これらは毎フレーム JSON シリアライズ +
    // evaluateJavascript でメッセージスレッドと WebView の JS スレッド双方を占有するため、
    // 送り続けると WebView 側にイベントが溜まり、操作や描画が固まって見える（特に EQ のスペクトラム）。
    const auto nowMs = juce::Time::getMillisecondCounter();
    updatePeerBoundsActivity(nowMs);
    if (nowMs - lastHandleResizeMs < kResizeQuietMs || nowMs - lastPeerBoundsChangeMs < kPeerBoundsQuietMs)
        return;

#if JUCE_LINUX || JUCE_BSD
    // リサイズ落ち着き後の強制再同期（2 tick に分割した 1px ジグル）。editor が既に最終サイズだと
    //  resized() が発火せず、ホストのコンテナ窓が中間サイズで取り残されても再同期されない。
    //  1px だけ変えて戻すことで guiRequestResize/webView.setBounds を再発火させ収束。2 tick に
    //  分けるのは、同期連続 setBounds が WebKitGTK の描画を固める不具合を避けるため。
    if (resyncStep2Pending)
    {
        resyncStep2Pending = false;
        const juce::ScopedValueSetter<bool> selfDriven(resizeSelfDriven, true);
        setSize(resyncTargetW, resyncTargetH);
    }
    else if (!settleReconcileDone
        && !resizeAckPending
        && isVisible()
        && (juce::Time::getMillisecondCounter() - lastResizeActivityMs) > 120)
    {
        settleReconcileDone = true;
        resyncTargetW = getWidth();
        resyncTargetH = getHeight();
        resyncStep2Pending = true;
        const juce::ScopedValueSetter<bool> selfDriven(resizeSelfDriven, true);
        setSize(resyncTargetW, juce::jmax(1, resyncTargetH - 1));
    }
#endif

   #if defined(JUCE_WINDOWS)
    // 各フレームで HWND の DPI 変化をチェック（ディスプレイ間移動対応）
    pollAndMaybeNotifyDpiChange();
   #endif

    updateRemoteUi();

    updateViewedUnit();
    emitVu();
    if (viewedUnit == zs::kNoUnit)
        return;

    auto& unit = audioProcessor.getUnit(viewedUnit);
    if (unit.type() == zs::EffectType::eq)
    {
        emitEqMeters(unit);
        emitSpectrum(unit);
    }
    else
    {
        emitDynamicsMeters(unit);
        emitWaveform(unit);
    }
}

void ZeroStripAudioProcessorEditor::updatePeerBoundsActivity(juce::uint32 nowMs)
{
    if (auto* peer = getPeer())
    {
        const auto bounds = peer->getBounds();
        if (haveLastPeerBounds && bounds != lastPeerBounds)
            lastPeerBoundsChangeMs = nowMs;
        lastPeerBounds = bounds;
        haveLastPeerBounds = true;
    }
}

void ZeroStripAudioProcessorEditor::updateViewedUnit()
{
    const auto* shown = audioProcessor.getUnitInSlot(audioProcessor.getSlots().getActiveSlot());
    const int next = shown != nullptr ? shown->index() : zs::kNoUnit;
    if (next == viewedUnit)
        return;
    if (viewedUnit != zs::kNoUnit)
        audioProcessor.getUnit(viewedUnit).setViewed(zs::EffectUnit::Viewer::editor, false);
    viewedUnit = next;
    if (viewedUnit == zs::kNoUnit)
        return;

    auto& unit = audioProcessor.getUnit(viewedUnit);
    unit.setViewed(zs::EffectUnit::Viewer::editor, true);
    const auto spectrum = unit.getSpectrum();
    lastPreSpectrumGeneration  = spectrum.preGeneration;
    lastPostSpectrumGeneration = spectrum.postGeneration;
}

// どのイベントにも、どのユニットの値かを付ける。タブを切り替えた直後に、前のユニットの分が後から届くことがあるため
void ZeroStripAudioProcessorEditor::emitDynamicsMeters(const zs::EffectUnit& unit)
{
    const auto values = unit.getMeters();
    const auto toDb = [floor = unit.meterFloorDb()](float gain)
    { return static_cast<double>(juce::Decibels::gainToDecibels(gain, floor)); };
    const int mode = juce::roundToInt(
        audioProcessor.getState().getRawParameterValue(zs::unitIdPrefix(unit.index()) + "METERING_MODE")->load());

    juce::DynamicObject::Ptr meter { new juce::DynamicObject{} };
    juce::DynamicObject::Ptr input { new juce::DynamicObject{} };
    juce::DynamicObject::Ptr output{ new juce::DynamicObject{} };
    if (mode == 2) // Momentary（LKFS）
    {
        input ->setProperty("momentary", static_cast<double>(values.inMomentary));
        output->setProperty("momentary", static_cast<double>(values.outMomentary));
    }
    else if (mode == 1) // RMS
    {
        input ->setProperty("rmsLeft",  toDb(values.inRmsL));
        input ->setProperty("rmsRight", toDb(values.inRmsR));
        output->setProperty("rmsLeft",  toDb(values.outRmsL));
        output->setProperty("rmsRight", toDb(values.outRmsR));
    }
    else // Peak
    {
        input ->setProperty("truePeakLeft",  toDb(values.inPeakL));
        input ->setProperty("truePeakRight", toDb(values.inPeakR));
        output->setProperty("truePeakLeft",  toDb(values.outPeakL));
        output->setProperty("truePeakRight", toDb(values.outPeakR));
    }
    meter->setProperty("unit", unit.index());
    meter->setProperty("meteringMode", mode);
    meter->setProperty("input",  input.get());
    meter->setProperty("output", output.get());
    meter->setProperty("grDb",   static_cast<double>(unit.gainToReductionDb(values.minGain)));
    meter->setProperty("detectorDb", static_cast<double>(values.detectorDb));
    webView.emitEventIfBrowserIsVisible("meterUpdate", meter.get());
}

void ZeroStripAudioProcessorEditor::emitEqMeters(const zs::EffectUnit& unit)
{
    const auto values = unit.getMeters();
    const auto side = [floor = unit.meterFloorDb()](float peakL, float peakR, float rmsL, float rmsR, float momentary)
    {
        const auto toDb = [floor](float gain) { return static_cast<double>(juce::Decibels::gainToDecibels(gain, floor)); };
        juce::DynamicObject::Ptr result { new juce::DynamicObject{} };
        result->setProperty("peakLeft",  toDb(peakL));
        result->setProperty("peakRight", toDb(peakR));
        result->setProperty("rmsLeft",   toDb(rmsL));
        result->setProperty("rmsRight",  toDb(rmsR));
        result->setProperty("momentary", static_cast<double>(momentary));
        return juce::var(result.get());
    };
    juce::DynamicObject::Ptr meter { new juce::DynamicObject{} };
    meter->setProperty("unit", unit.index());
    meter->setProperty("input",  side(values.inPeakL, values.inPeakR, values.inRmsL, values.inRmsR, values.inMomentary));
    meter->setProperty("output", side(values.outPeakL, values.outPeakR, values.outRmsL, values.outRmsR, values.outMomentary));
    webView.emitEventIfBrowserIsVisible("meterUpdate", meter.get());
}

void ZeroStripAudioProcessorEditor::emitWaveform(zs::EffectUnit& unit)
{
    // 60 Hz で読むので、普通は 3〜4 個ずつ。新しい slice が無いときは送らない（画面は前の絵を残す）
    constexpr int kMaxSlices = 256;
    std::array<float, kMaxSlices> peaks, gains;
    const int count = unit.waveform.read(static_cast<int>(zs::EffectUnit::Viewer::editor), peaks.data(), gains.data(),
                                         kMaxSlices, false);
    if (count == 0)
        return;

    juce::Array<juce::var> peakValues, reductions;
    peakValues.ensureStorageAllocated(count);
    reductions.ensureStorageAllocated(count);
    for (int i = 0; i < count; ++i)
    {
        peakValues.add(static_cast<double>(peaks[static_cast<size_t>(i)]));
        reductions.add(static_cast<double>(unit.gainToReductionDb(gains[static_cast<size_t>(i)])));
    }
    juce::DynamicObject::Ptr update { new juce::DynamicObject{} };
    update->setProperty("unit", unit.index());
    update->setProperty("sliceHz", static_cast<double>(unit.waveform.getSliceHz()));
    update->setProperty("peaks", peakValues);
    update->setProperty("grDb",  reductions);
    webView.emitEventIfBrowserIsVisible("waveformUpdate", update.get());
}

void ZeroStripAudioProcessorEditor::emitSpectrum(const zs::EffectUnit& unit)
{
    const auto spectrum = unit.getSpectrum();
    const bool hasPre  = spectrum.preGeneration  != lastPreSpectrumGeneration;
    const bool hasPost = spectrum.postGeneration != lastPostSpectrumGeneration;
    lastPreSpectrumGeneration  = spectrum.preGeneration;
    lastPostSpectrumGeneration = spectrum.postGeneration;
    if (! hasPre && ! hasPost)
        return;

    const auto toArray = [&spectrum](const float* bins)
    {
        juce::Array<juce::var> result;
        result.ensureStorageAllocated(spectrum.numBins);
        for (int i = 0; i < spectrum.numBins; ++i)
            result.add(static_cast<double>(bins[i]));
        return result;
    };
    juce::DynamicObject::Ptr update { new juce::DynamicObject{} };
    update->setProperty("unit", unit.index());
    update->setProperty("numBins", spectrum.numBins);
    if (hasPre)  update->setProperty("pre",  toArray(spectrum.pre));
    if (hasPost) update->setProperty("post", toArray(spectrum.post));
    webView.emitEventIfBrowserIsVisible("spectrumUpdate", update.get());
}

void ZeroStripAudioProcessorEditor::emitVu()
{
    const auto levels = audioProcessor.getVuLevels();
    juce::DynamicObject::Ptr update { new juce::DynamicObject{} };
    update->setProperty("numChannels", levels.numChannels);
    update->setProperty("left",  static_cast<double>(levels.db[0]));
    update->setProperty("right", static_cast<double>(levels.db[1]));
    webView.emitEventIfBrowserIsVisible("vuUpdate", update.get());
}

juce::var ZeroStripAudioProcessorEditor::handleStripAction(const juce::Array<juce::var>& args)
{
    auto& slots = audioProcessor.getSlots();
    const auto action = args.size() > 0 ? args[0].toString() : juce::String{};
    if (action == "insert" && args.size() >= 3)
    {
        const int effect = static_cast<int>(args[2]);
        slots.insert(static_cast<int>(args[1]), effect >= 0 && effect < zs::kNumEffectTypes
                                                    ? std::make_optional(static_cast<zs::EffectType>(effect))
                                                    : std::nullopt);
    }
    else if (action == "move" && args.size() >= 3)
        slots.move(static_cast<int>(args[1]), static_cast<int>(args[2]));

    juce::Array<juce::var> values;
    for (const int unit : slots.layout())
        values.add(zs::slotValueFromUnit(unit));
    return values;
}

juce::var ZeroStripAudioProcessorEditor::remoteInfoToVar(const ZeroStripAudioProcessor::RemoteInfo& info)
{
    juce::DynamicObject::Ptr obj { new juce::DynamicObject{} };
    obj->setProperty("available", info.available);
    obj->setProperty("enabled", info.enabled);
    obj->setProperty("running", info.running);
    obj->setProperty("connected", info.connected);
    obj->setProperty("status", info.status);
    return juce::var(obj.get());
}

void ZeroStripAudioProcessorEditor::updateRemoteUi()
{
    // スマホの "Identify": プラグイン枠を点滅させて、どのインスタンスか見分けられるようにする
    if (remoteUiReady && audioProcessor.consumeRemoteIdentifyRequest())
        webView.emitEventIfBrowserIsVisible("remoteIdentify", juce::var{ true });

    // 接続状態は変化したときだけ WebUI へ送る（timerCallback は 60Hz なので約 4Hz で確認）
    if (++remoteStatusTick < 15)
        return;
    remoteStatusTick = 0;
    const auto info = audioProcessor.getRemoteInfo();
    if (info.available && (info.enabled != lastRemoteInfo.enabled || info.running != lastRemoteInfo.running
                           || info.connected != lastRemoteInfo.connected || info.status != lastRemoteInfo.status))
    {
        lastRemoteInfo = info;
        webView.emitEventIfBrowserIsVisible("remoteStatus", remoteInfoToVar(info));
    }
}
