必ず日本語で回答すること。

## ZeroStrip 開発用 ルール（CLAUDE）

この文書は JUCE + WebView（Vite/React/MUI）構成で「Gate / Comp / EQ / Limit を 5 つのスロットに差すチャンネルストリップ」を実装するための合意ルールです。開発時の意思決定や PR レビューの基準として用います。4 つのエフェクトは ZeroGate / ZeroComp / ZeroEQ / ZeroLimit、VU メーターは TinyVU、タブの操作は Synth-80 FX に揃えます。

### 目的とスコープ

- **目的**: 既存の Zero シリーズ 4 つを、1 つのプラグインの中で好きな順に使う。音は単体の製品を並べたときとビット単位で同じ、レイテンシーは 0
- **対象フォーマット**: VST3 / AU / AAX / CLAP / Standalone（Windows / macOS）+ VST3 / LV2 / CLAP / Standalone（Linux）
- **機能要件**:
  - 5 スロット。既定は Gate / Comp / EQ / Limit / Empty。同じエフェクトを何台差してもよい
  - タブ: クリックで開く、ドラッグで並べ替え、左の ● でそのエフェクトだけバイパス、右の ▼ で種類を選ぶ。左端の ● は全体のバイパス
  - 出力ゲイン（小さいノブと数値）→ VU メーター（L / R）。0 VU の基準値を打てる
  - スマホリモート（JmRemote）

### ユニットとパラメータ

- エフェクト 1 台を**ユニット**と呼ぶ。4 種 × 5 台 = 20 台分を最初から持つ（番号 = 種類 × 5 + 何台目か）
- **パラメータはスロットではなくユニットに付く**（`GATE1_THRESHOLD`、`EQ2_BAND0_FREQ`）。スロットに付けると、並べ替えたときに、描いたオートメーションが別のエフェクトを動かしてしまうため。`_` の後ろは元製品の ID と同じ
- `SLOT_1`〜`SLOT_5`: 0 = Empty、1〜5 = Gate 1〜5、6〜10 = Comp、11〜15 = EQ、16〜20 = Limit。オートメーションできる
  - 同じユニットが 2 つのスロットに入ったら、前の方だけが効く（`withoutDuplicates`）
- 全体のパラメータ: `BYPASS`、`OUTPUT_GAIN`（-24..+24 dB）、`VU_REFERENCE`（-24..0 dBFS、既定 -18、表示だけ）、`ACTIVE_SLOT`（開いているスロット。オートメーションの一覧には出さない）
- 差し込むとき（`SlotEditor::insert`）は、使っていない一番小さい番号のユニットを**既定値に戻して**から差す。同じ種類を選び直したときは何もしない

### 音声処理

- 流れ: 入力 → 5 スロット（`StripChain`）→ OUTPUT_GAIN → VU → 全体のバイパス
- `StripChain` は、鳴っている間に並びが変わると、(1) 外すもの・動かすものを 10 ms で処理前の音へ戻し、(2) 並びを入れ替え、(3) 入ってきたものを 10 ms で処理した音へ戻す。動かないユニットは処理し続ける
- 1 回の並べ替えで SLOT がいくつも変わるので、`SlotEditor::ScopedEdit` の間は audio thread に前の並びを見せ続ける
- `EffectUnit` は元製品の `processBlock` と同じ順に処理する。順番を変えると元製品との一致が崩れる
- メーター・波形・スペクトラムは、画面かスマホが見ているユニットだけ計算する（`setViewed`）
- サイドチェインの入力は 1 つ。SIDECHAIN が ON の Gate / Comp が全部それを聞く

### 元製品の写し

- `scripts/sync-effects.mjs` が、DSP・パラメータ ID・画面の部品・テスト用のパラメータ一覧を元製品から写す。**写したファイルは直接編集しない**
- 画面の部品は、写すときに「いま表示しているユニット」のパラメータとイベントを読むように書き換えられる（`effects/paramScope.ts`、`effects/unitBridge.ts`）
- `*Unit.*` と `Panel.tsx` は ZeroStrip のもの。元製品の `PluginProcessor` と `App.tsx` を変えたら、こちらも見直す

### ブリッジ / メッセージ設計

- JS → C++（`callNative` 経由）:
  - `strip_action("insert", slot, effect)` / `strip_action("move", from, to)` — どちらも新しい並び（SLOT の値 5 つ）を返す。`effect` は 0..3、範囲外は Empty
  - `system_action("ready")`、`system_action("forward_key_event", payload)`、`open_url(url)`、`window_action(...)`、`remote_action(...)` — ほかの製品と同じ
- C++ → JS（開いているスロットのユニットの分だけ送る）: `meterUpdate`、`waveformUpdate`、`spectrumUpdate`。ほかに `vuUpdate`（いつも）、`dpiScaleChanged`、`remoteStatus`、`remoteIdentify`

### スマホリモート

- 結線は `plugin/src/remote/ZeroStripRemote.*`。見せるもの（パラメータ、メーターの項目、固有コマンド）は、JmRemote の `docs/04-plugin-integration.md` の ZeroStrip の節と揃える
- スマホの画面は JmRemote の `web/src/products/zerostrip`。パラメータやメーターの項目を変えたら、両方直す

### UI/UX 原則

- ダークテーマ前提。MUI v9、`@fontsource/jost` をデフォルトフォントに使用
- 上のカードの高さは 72 px（`PluginEditor.h` の `kStripCardHeight` と `App.tsx`）。窓は最小 640 × 472、初期 760 × 612、最大 2560 × 1440。幅と高さそれぞれについて 4 製品の一番大きい値を取り、高さにカードの分を足したもの（最小は ZeroEQ の幅 640 と ZeroGate の高さ 400、初期は ZeroEQ の 760 × 540）。`PluginEditor` と `App.tsx` の値を揃える
- 数値入力欄は `block-host-shortcuts` クラスでキーイベントの DAW 転送を抑制
- プラグインの画面に出す文章は英語だけ

### コーディング規約

- C++: 明示的な型、早期 return、2 段以上の深いネスト回避。例外は原則不使用。名前空間は `zs`
- TypeScript: any 型は禁止。ESLint。コンポーネントは疎結合・小さく。`useEffect` は最小限
- コメントは日本語で「なぜ」を中心に要点のみ

### ビルド

- テスト: 各形式のビルド前にユニットテスト（`tests/`）が自動で走る。詳しくは [AGENTS.md](./AGENTS.md) の「テスト」
- Dev: WebView は `http://127.0.0.1:5173`（Vite dev server）
- Prod: `webui build` を zip 化 → `juce_add_binary_data` で埋め込み
- AAX SDK は `aax-sdk/` 配下に配置された場合のみ自動的に有効化。署名は `.env` に PACE 情報（ZeroStrip 用の Wrap Config GUID）がある場合だけ
- LV2URI: `https://junmurakami.com/apps/zerostrip`、CLAP ID / Bundle ID: `com.junmurakami.zerostrip`、プラグインコード `ZrSt`。どれもバージョンを跨いで変更しない

### Web デモ（WASM）

- https://zerostrip-demo.web.app/ 。`wasm/` は `plugin/src` の `StripChain`・各 `*Unit`・DSP・`VuMeter` を**そのまま**コンパイルする（移植版は無い）。JUCE も音声処理のモジュールは本物で、`juce_audio_processors` だけ `wasm/src/shim/` の最小限の代わりを使う。プラグインのソースが新しい JUCE の型や関数を使い始めたら、shim にも足す
- `wasm/src/strip_engine.h` は `PluginProcessor::processBlock` と `PluginEditor` の `emit*` に当たる部分。**この 2 つを変えたら合わせる**。スロットの操作（`SlotEditor`）は `webui/src/bridge/web/WebParamState.ts` にある
- パラメータの一覧は `tests/parameters.txt` をビルド時に読む（写しは無い）
- WASM は denormal を 0 にできず、無音が続くと計算が何十倍も遅くなる。`addInaudibleNoise`（-300 dB）はそのためのもので、外さない
- Web だけの画面（再生バー、メニュー、外枠）は `main.web.tsx` からだけ読み込み、プラグインには入れない
- Web デモには外部入力が無いので、再生している音そのものをサイドチェインとみなす
- **DSP を変えたら WASM も作り直す**。macOS / Linux は `bash wasm/build.sh`。Windows は PowerShell で（`emsdk` は隣のフォルダ）:

  ```powershell
  ..\emsdk\emsdk_env.ps1
  New-Item -ItemType Directory -Force wasm\build, wasm\dist, webui\public-web\wasm | Out-Null
  cd wasm\build
  emcmake.bat cmake .. -G Ninja
  ninja
  Copy-Item -Force dist\zerostrip_dsp.wasm ..\dist\
  Copy-Item -Force dist\zerostrip_dsp.wasm ..\..\webui\public-web\wasm\
  ```

### JUCE パッチ機構（Linux WebView 修正）

- `patches/juce-webview-linux-{utf8,ldpath,soname,childlog,focus}.patch` を `cmake/ApplyJucePatch.cmake` が configure 時に冪等適用する（`git apply --reverse --check` で適用済みを判定し、未適用のみ apply）。**適用失敗・パッチ欠落は FATAL**（かつて WARNING で握りつぶし、パッチ無しバイナリを黙って出荷する事故があった）。失敗時は **touched files を `git checkout HEAD --` で pristine 化して全パッチを再適用する自動リカバリ**を持つ（旧版が焼き込まれた stale ツリーを回復）。
  - utf8: 非ASCII文字化け修正（＋LV2 HiDPI） / ldpath: WebView 子プロセスの `LD_LIBRARY_PATH` サニタイズ＋`GDK_BACKEND=x11` 固定 / soname: `dlopen` をバージョン付き SONAME（`.so.0` 等）へフォールバック / childlog: 子プロセスの stdout/stderr をログへ dup2 / focus: 開いた直後から WebView にキーボードフォーカスを渡す（無いと最初のクリックまでキーが捨てられる）。**この順序でのみ適用可**（childlog は soname が追加した行を文脈に含む）。
  - **JUCE 9 用のパッチは `patches/juce-9/`**（マスターも `../JuceMasterPatches/juce-9/`）。`patches/` 直下は JUCE 8 用で、どちらを使うかは `JUCE/CMakeLists.txt` の版番号で自動で決まる。JUCE 9 では soname が不要になり、LV2 の 2 つ（`juce-lv2-linux-scale`: ホストの表示倍率、`juce-lv2-linux-embedded-size`: Ardour で窓を広げられない問題）が加わる
- **JUCE の C/C++ ソースは CRLF**（`git show HEAD:*.cpp` の生バイトが `\r\n`。autocrlf 副作用ではなくリポジトリの blob 自体）。よってパッチも **CRLF 必須**。`.gitattributes` の `patches/**/*.patch text eol=crlf` で、コミットしたマシンの改行設定に依存せず**チェックアウト時に必ず CRLF を実体化**する（`-text` はバイト保全なので、どこかのマシンで LF 保存されると劣化し configure が FATAL する）。
- **マスター同期**: パッチの唯一の置き場は、このリポジトリの隣にクローンした `../JuceMasterPatches`（GitHub の `Jun-Murakami/JuceMasterPatches`）。あれば、configure 時にローカル `patches/` へ**生ファイルコピーで上書き同期**される（`configure_file COPYONLY`＝gitattributes を貫通）。**パッチの追加・編集は `../JuceMasterPatches` で行い、そこでコミットする**。同期されたローカル `patches/` も一緒にコミットする（隣にクローンが無いマシンと Docker の container は、こちらを使う）。**ローカルだけを直すと、次の configure で黙って旧版へ戻る**。`JuceMasterPatches` は `.gitattributes` の `*.patch -text` で改行を固定している（JUCE 用は CRLF）ので、外さないこと。
- 姉妹8リポ（MixCompare / TinyVU / ZeroComp / ZeroEQ / ZeroGate / ZeroLimit / ZeroStrip / TestTone）で同一機構。JUCE submodule commit が揃っていればパッチは共有可。

### バージョン管理

- `VERSION` ファイルで一元管理。CMake と `build_windows.ps1` がここから読む
- `webui/package.json` の `version` も手動で同期する
- コミットは**ユーザが明示的に指示しない限り行わない**
