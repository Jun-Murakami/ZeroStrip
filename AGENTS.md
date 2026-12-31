# ZeroStrip — AGENTS

このリポジトリで作業する AI コーディングエージェント向けの要点サマリです。詳細は [CLAUDE.md](./CLAUDE.md) を参照してください。

## プロジェクト

- JUCE + WebView（Vite/React/MUI）のオーディオプラグイン
- 5 つのスロットに Gate / Comp / EQ / Limit を好きな順に差す、ゼロレイテンシーのチャンネルストリップ。最後に出力ゲインと VU メーター
- 4 つのエフェクトは ZeroGate / ZeroComp / ZeroEQ / ZeroLimit と同じ音声処理・同じ操作子。VU メーターは TinyVU のもの

## ディレクトリ概観

- `plugin/src/` — JUCE プラグイン本体（C++）
  - `PluginProcessor.*`, `PluginEditor.*`, `ParameterIDs.h`
  - `StripChain.*` — 5 スロットを順に通す。鳴っている間の並べ替えと差し替えをクリックなしで行う
  - `SlotEditor.*` — スロットの差し替え・並べ替え。プラグイン画面とスマホが同じここを通る
  - `effects/EffectTypes.h` — ユニット（エフェクト 1 台）の番号と、SLOT の値の意味
  - `effects/EffectUnit.*` — 1 台分の共通処理（メーター、バイパス、波形）。`effects/<種類>/*Unit.*` がパラメータと DSP をつなぐ
  - `effects/<種類>/dsp/`・`ParameterIDs.h`、`vu/VuMeter.*` — **元製品の写し**
  - `remote/ZeroStripRemote.*` — スマホリモート（JmRemote）の製品結線層
- `webui/src/` — Vite + React 19 + MUI v9 フロントエンド
  - `App.tsx`、`components/StripTabs.tsx`（タブ）、`components/OutputSection.tsx`（出力ノブと VU）、`components/EffectPanel.tsx`
  - `effects/<種類>/Panel.tsx` — 各エフェクトの画面。それ以外の `effects/<種類>/` の部品は**元製品の写し**

## 作業するうえでの原則

1. **写しは直接編集しない**。元製品で直してから `node scripts/sync-effects.mjs --write` で写す。引数なしで流すと、違いの有無だけを調べる
2. オーディオスレッド上では確保 / ロック / I/O を行わない
3. パラメータの ID・範囲・既定値と、SLOT の値の並びは変えない（保存されたセッションが壊れる）
4. TypeScript は `any` 禁止。購読系は `useSyncExternalStore`
5. 画面のボタンやスマホのコマンドから SLOT を直接書かず、`SlotEditor` を通す

## ビルド

- Windows（本番配布）: `powershell -File build_windows.ps1 -Configuration Release` — WebUI ビルド → VST3 / CLAP / AAX / Standalone コンパイル → AAX 署名（`.env` に PACE 情報あれば）→ ZIP 梱包 → Inno Setup インストーラ生成
- Windows（開発）: `cmake -B build -G "Visual Studio 17 2022" -A x64 && cmake --build build --config Debug --target ZeroStrip_VST3`
- macOS: `./build_macos.zsh`
- Linux: `bash build_linux.sh` — VST3 / LV2 / CLAP / Standalone をビルドし `releases/<VERSION>/ZeroStrip_<VERSION>_Linux_VST3_LV2_CLAP_Standalone.zip` を生成。配布用は親フォルダの `build-in-docker.sh`（AlmaLinux 8 のコンテナ）で作る
- WebUI dev: `cd webui && npm install && npm run dev`。プラグイン無しで画面だけ見るときは `npm run dev:mock`
- 型チェックのみ: `cd webui && npx tsc -b --noEmit`
- Web デモ: WASM を作ってから `cd webui && npm run dev:web` / `build:web` / `deploy:web`（https://zerostrip-demo.web.app/）。WASM の作り方は CLAUDE.md の「Web デモ」

## テスト

- `tests/` のユニットテスト（Catch2）は、VST3 などの各形式をビルドする前に自動で走り、失敗するとビルドが止まる。コードもテストも変わっていなければ飛ばす
- テストだけ: `cmake --build build --config Debug --target ZeroStrip-tests` → `ctest --test-dir build -C Debug --output-on-failure`
- `tests/support/` は JUCE の Zero シリーズ・MixCompare・TinyVU・TestTone と同じ内容。直すときは全製品に写す。製品ごとの違いは `tests/ProductConfig.h` に書く
- `tests/test_slots.cpp`（差し替え・並べ替え・クリック）、`test_effects.cpp`（元製品と同じパラメータか、台数分が独立しているか）、`test_meters.cpp`
- パラメータの ID・範囲・既定値は `tests/parameters.txt`、エフェクトごとの分は `tests/effects/*.txt`（元製品の `tests/parameters.txt` の写し）と照合する。意図した変更なら、環境変数 `UPDATE_PARAMETER_SNAPSHOT=1` を付けてテストを 1 回実行し、差分をコミットする
- 急いで繰り返すときは `-DZEROSTRIP_TEST_GATE=OFF`、GitHub に出られない環境では `-DZEROSTRIP_UNIT_TESTS=OFF`
- 実際の DAW での確認は、リポジトリの親フォルダの `docs/daw-smoke-test/README.md` の手順で行う。元製品 4 つを並べた音とビット単位で比べる `tools/windows/null.py`、タブとスマホの操作を試す `tools/windows/strip.py` がある

## よく使う拡張ポイント

- 元製品を直したとき: `node scripts/sync-effects.mjs --write` → パラメータが増えていれば `effects/<種類>/*Unit.cpp` の登録と `Panel.tsx` に足す → テスト
- 新しい種類のエフェクトを足す: `EffectTypes.h` の **最後** に足し（途中に入れると SLOT の値の意味が変わる）、`*Unit`・`Panel.tsx`・`sync-effects.mjs`・JmRemote（`web/src/products/zerostrip` とコマンドの `effect`）にも足す
- 新規 DAW 互換対応: `KeyEventForwarder.cpp` の `resolveHostWindowForForwarding` / `handleDefaultPostMessage`
