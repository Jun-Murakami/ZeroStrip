# ZeroStrip

A **zero-latency** channel strip for broadcast, streaming, and live production. It has five slots for the four Zero effects: gate, compressor, equalizer, and limiter. Built with JUCE + WebView (Vite / React 19 / MUI 9). Ships as **VST3 / AU / AAX / CLAP / Standalone** on Windows / macOS and **VST3 / LV2 / CLAP / Standalone** on Linux.

## Highlights

- **0-sample latency** — no lookahead, no oversampling, in every effect.
- **Five slots, any order** — a new instance starts with Gate → Comp → EQ → Limit and one empty slot. Any effect can go into any slot, and the same effect can be used up to five times.
- **The same sound as the single plugins** — the effects run the same DSP source files as [ZeroGate](https://github.com/Jun-Murakami/ZeroGate), [ZeroComp](https://github.com/Jun-Murakami/ZeroComp), [ZeroEQ](https://github.com/Jun-Murakami/ZeroEQ), and [ZeroLimit](https://github.com/Jun-Murakami/ZeroLimit). With the same settings, the output is bit-identical to the four plugins in a row.
- **Automation follows the effect, not the slot** — the parameters belong to `Gate 1`, `EQ 2`, and so on. When you change the order, the automation you have written still moves the same effect.
- **Click-free switching** — changing the order, swapping an effect, and bypassing are 10 ms crossfades. Effects that stay where they are keep running untouched.
- **Output with stereo VU meters** — the last stage of the strip is an output gain, followed by the VU meters of [TinyVU](https://github.com/Jun-Murakami/TinyVU).

## Layout

- Top card — from left to right:
  - The dot that bypasses the whole strip.
  - The five slots, in the order the sound passes through them.
    - Click a tab to open its effect.
    - Drag a tab to change the order.
    - Click the dot on its left to bypass only that effect.
    - Click the ▼ on its right to choose Gate, Comp, EQ, Limit, or Empty.
  - The output gain, a knob with a number you can type into.
  - The VU meters, and the level that reads 0 VU.
- Bottom card — the effect in the open slot. Its controls are the ones of the single plugin; see its README for what they do.

A newly inserted effect starts with its default settings. In the DAW's parameter list, each effect is shown with a number, such as `EQ 2`. Point at a tab to see which one it holds.

The plugin window is resizable (minimum 640 × 472, default 760 × 612).

## Using the plugin in GarageBand

The first time you insert ZeroStrip in GarageBand, macOS may ask whether to lower GarageBand's security settings. It asks because the plugin declares that it uses files and the network.

1. Choose the button that lowers the security settings.
2. Quit GarageBand and open it again. Until you do, the plugin shows a warning mark and its window does not open.

You only need to do this once. Logic Pro does not need this step.

## Remote control from your phone

ZeroStrip can be controlled from a phone or tablet on the same Wi-Fi, with nothing to install on the phone. Install **JmRemote Hub** on the computer that runs your DAW and pair your phone with a QR code. We recommend adding the page to your phone's Home Screen, so that you can open it with one tap. See [JmRemote Hub](https://jun-murakami.web.app/apps/remotehub) for the setup. JmRemote is open source: the full guide and the source code are on [GitHub](https://github.com/Jun-Murakami/JmRemote).

## Requirements

- CMake 3.22+
- C++17 toolchain
  - Windows: Visual Studio 2022 with the C++ workload
  - macOS: Xcode 14+
  - Linux: gcc 13+ / clang + the apt packages listed under [Building on Linux](#building-on-linux)
- Node.js 18+ and npm (for the WebUI)
- JUCE (included as a submodule)
- `clap-juce-extensions` (also a git submodule, used for the CLAP target on every platform)
- Optional: AAX SDK for Pro Tools builds (drop at `aax-sdk/`)
- Optional: Inno Setup 6 for the Windows installer

## Getting started

```bash
# 1. Clone with submodules
git clone <this-repo>
cd ZeroStrip
git submodule update --init --recursive

# 2. WebUI dependencies
cd webui && npm install && cd ..

# 3. Build (Windows, Release distribution)
powershell -ExecutionPolicy Bypass -File build_windows.ps1 -Configuration Release
# → produces releases/<VERSION>/ZeroStrip_<VERSION>_Windows_VST3_AAX_CLAP_Standalone.zip
#   and (if Inno Setup 6 is installed) ZeroStrip_<VERSION>_Windows_Setup.exe

# 4. Build (macOS)
./build_macos.zsh

# 5. Build (Linux — see "Building on Linux" below)
bash build_linux.sh
```

### Building on Linux

Should work on any modern glibc-based distro with `webkit2gtk-4.1` available.

```bash
sudo apt update
sudo apt install -y \
  build-essential pkg-config cmake ninja-build git \
  libasound2-dev libjack-jackd2-dev libcurl4-openssl-dev \
  libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev libxi-dev \
  libwebkit2gtk-4.1-dev libglu1-mesa-dev mesa-common-dev libgtk-3-dev

git submodule update --init --recursive   # JUCE + clap-juce-extensions
bash build_linux.sh                        # Release VST3 / LV2 / CLAP / Standalone + zip
```

Output:

- Build artefacts: `build-linux/plugin/ZeroStrip_artefacts/Release/{VST3,LV2,CLAP,Standalone}/`
- Auto-installed: `~/.vst3/ZeroStrip.vst3`, `~/.lv2/ZeroStrip.lv2`, `~/.clap/ZeroStrip.clap`
- Distribution zip: `releases/<VERSION>/ZeroStrip_<VERSION>_Linux_VST3_LV2_CLAP_Standalone.zip`

LV2 is gated behind `if(UNIX AND NOT APPLE)` in CMake, so it is built on Linux only. CLAP is built on Windows, macOS and Linux. AU and AAX are skipped on Linux as expected.

### Manual CMake build (for development)

```bash
# Windows (Debug)
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target ZeroStrip_VST3

# macOS (Debug)
cmake -B build -G Xcode
cmake --build build --config Debug --target ZeroStrip_VST3
```

### Development mode (hot-reload WebUI)

```bash
# Terminal A: Vite dev server
cd webui && npm run dev

# Terminal B: Debug build of the plugin
cmake --build build --config Debug --target ZeroStrip_Standalone
```

Debug builds load the WebUI from `http://127.0.0.1:5173`. Release builds embed the bundled assets via `juce_add_binary_data`.

To work on the look of the UI without building the plugin, `npm run dev:mock` serves it in a browser with a stand-in for the plugin (http://127.0.0.1:5194).

### Web demo (WebAssembly)

The [web demo](https://zerostrip-demo.web.app/) runs the plugin's own C++ sources (slots, effects, VU meters) in the browser, together with the JUCE audio modules they need.

```bash
# Build the WASM module (requires Emscripten activated in the shell)
bash wasm/build.sh   # emits webui/public-web/wasm/zerostrip_dsp.wasm

cd webui
npm run dev:web      # http://127.0.0.1:5174
npm run build:web    # dist/ ready for static hosting
npm run deploy:web   # requires the Firebase CLI and access to the zerostrip-demo project
```

## Parameters

| ID             | Type       | Range / Values                                    | Default | Notes |
| -------------- | ---------- | ------------------------------------------------- | ------- | ----- |
| `BYPASS`       | bool       | off / on                                          | off     | Same as the host's bypass. The input passes through bit-identical; switching is a 10 ms crossfade. |
| `OUTPUT_GAIN`  | float (dB) | -24 .. +24                                        | 0 dB    | Gain after the last slot, before the VU meters. |
| `VU_REFERENCE` | float      | -24 .. 0 dBFS                                     | -18     | The level that reads 0 VU. Display only. |
| `SLOT_1` .. `SLOT_5` | choice | Empty, Gate 1..5, Comp 1..5, EQ 1..5, Limit 1..5 | Gate 1, Comp 1, EQ 1, Limit 1, Empty | What the slot holds. If the same effect is named in two slots, only the first one counts. |

Each effect has its own set of parameters: `GATE1_` .. `GATE5_`, `COMP1_` .. `COMP5_`, `EQ1_` .. `EQ5_`, and `LIMIT1_` .. `LIMIT5_`, followed by the ID the single plugin uses (for example `GATE1_THRESHOLD` or `EQ2_BAND0_FREQ`). Ranges and defaults are the same as in the single plugins:
[ZeroGate](https://github.com/Jun-Murakami/ZeroGate#parameters),
[ZeroComp](https://github.com/Jun-Murakami/ZeroComp#parameters),
[ZeroEQ](https://github.com/Jun-Murakami/ZeroEQ#parameters),
[ZeroLimit](https://github.com/Jun-Murakami/ZeroLimit#parameters).

## Sidechain

The plugin has one external sidechain input. Every Gate and Comp whose Side-Chain switch is on listens to it.

## Latency verification

ZeroStrip reports **0 samples** to the host. To confirm empirically in your DAW:

1. Open the plugin info / delay compensation display — e.g. in Cubase the MixConsole insert header shows `Latency: 0 samples`.
2. Null test — duplicate a clip on two tracks; insert ZeroStrip on one, and ZeroGate, ZeroComp, ZeroEQ, and ZeroLimit with the same settings on the other; invert the polarity of one of them; sum. The result is silence.

## Host compatibility notes

- **Pro Tools (AAX) on Windows**: the UI follows the scale of the display, as in other hosts. The editor defers a `setSize()` enforcement on the next message-loop iteration to overcome hosts that open the plugin below the declared minimum size.
- **All hosts**: a per-monitor DPI poll runs on a 30 Hz timer and forces a re-layout when the DPI scale factor changes (useful when dragging the plugin window between monitors).

## Directory layout

```
ZeroStrip/
├─ plugin/              # JUCE plugin (C++)
│  ├─ src/
│  │  ├─ PluginProcessor.*        # APVTS, the audio path: slots → output gain → VU → bypass
│  │  ├─ PluginEditor.*           # WebView init, Web↔APVTS relays, DPI polling
│  │  ├─ StripChain.*             # Runs the five slots, and changes their order without clicks
│  │  ├─ SlotEditor.*             # Insert / move, used by the editor and by the phone
│  │  ├─ effects/
│  │  │  ├─ EffectUnit.*          # One effect: meters, bypass, waveform
│  │  │  ├─ gate/ comp/ eq/ limit/
│  │  │  │  ├─ *Unit.*            # Connects the parameters to the DSP
│  │  │  │  └─ dsp/, ParameterIDs.h   # Copied from the single plugin
│  │  ├─ vu/VuMeter.*             # Copied from TinyVU
│  │  └─ remote/                  # Remote control from a phone (JmRemote)
│  └─ CMakeLists.txt
├─ wasm/                # Web demo: the same audio path for Emscripten
│  └─ src/
│     ├─ strip_engine.h           # The parts of PluginProcessor / PluginEditor that handle audio and meters
│     ├─ source_player.h          # Play / pause / seek / loop
│     └─ shim/                    # Minimal stand-in for juce_audio_processors
├─ webui/               # Vite + React 19 + MUI 9 frontend
│  ├─ public-web/                 # Web demo only: WASM, AudioWorklet, ZeroStripDemo.mp3
│  └─ src/
│     ├─ App.tsx                  # The two cards
│     ├─ main.web.tsx             # Entry of the web demo (the plugin uses main.tsx)
│     ├─ bridge/web/              # Web demo: replaces the bridge to the plugin
│     ├─ components/              # StripTabs, OutputSection, ...
│     └─ effects/<effect>/        # Panel.tsx, and parts copied from the single plugin
├─ tests/               # Unit tests (Catch2)
├─ scripts/
│  └─ sync-effects.mjs  # Copies the shared parts from the single plugins, or checks that they match
├─ cmake/               # Version.cmake, icon
├─ JUCE/                # Submodule
├─ aax-sdk/             # Optional — place the AAX SDK here to enable AAX builds
├─ installer.iss        # Inno Setup script for Windows installer
├─ build_windows.ps1    # Windows release build pipeline (WebUI + VST3 / CLAP / AAX / Standalone + signing + installer)
├─ build_macos.zsh      # macOS release build pipeline
├─ build_linux.sh       # Linux release build pipeline
├─ VERSION              # Single source of truth for the version string
└─ LICENSE
```

The parts marked as copied are not edited here. Change them in the single plugin, then run `node scripts/sync-effects.mjs --write` with its repository next to this one.

## License

This project is licensed under the **GNU Affero General Public License v3.0 or later** (AGPL-3.0-or-later) — see the [LICENSE](LICENSE) file for the full text.

It uses [JUCE](https://juce.com/) under the AGPLv3 option of its dual-licensing scheme. Other third-party SDKs (VST3 / AAX / WebView2 / etc.) are governed by their own licenses; the runtime dependency list is shown in the in-app *Licenses* dialog.

## Credits

Developed by **Jun Murakami**. Built on **JUCE** with an embedded **WebView2 / WKWebView** frontend.
