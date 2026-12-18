# minecraft-wiiu-dualscreen

Modified source and build overlay for [`mcwiiu-reconstructed`](https://github.com/Jacobwasbeast/mcwiiu-reconstructed) (Minecraft: Wii U Edition, Update v688).

This repository contains **only the modified C++/H++/GX2 shader/build files** (`source/` and `tools/`), preserving their exact relative paths for overlaying onto an upstream `mcwiiu-reconstructed` checkout. It contains **no game assets, no compiled binaries, no extracted retail shaders/tables, and no Nintendo keys**.

## Scope of Modifications

### 1. GX2 Renderer, 1080p AMD FidelityFX CAS, and MEM1 Aliasing
- **`source/platform/wiiu/Renderer.cpp`**, **`source/game/client/render/Renderer.hpp`**, **`source/platform/wiiu/shaders/GammaCASShader.inc`**:
  - **22 MB MEM1 reserved block aliasing (`reservedSize = 0x1600000`)**: Precomputes alignment and bounds for the TV 1080p color target (`mTVColourBuffer`), alpha buffer, and dedicated DRC surfaces before enabling 1080p output, ensuring MEM1 and Foreground Bucket headroom on retail Wii U hardware.
  - **Separate DRC depth/HiZ buffers**: Allocates an independent `854x480` `GX2_SURFACE_FORMAT_D_D24_S8_UNORM` depth buffer (`mDRCDepthBuffer`) and HiZ buffer (`GX2CalcDepthBufferHiZInfo` / `GX2InitDepthBufferHiZEnable`) inside the MEM1 reserved block alongside `mDRCResolvedBuffer` for independent GamePad world rendering (`StartGamePadWorld`, `StartSeparateGamePadUI`, `CanRenderSeparateGamePad`).
  - **Fused 720p -> 1080p AMD FidelityFX CAS + Gamma shader (`GammaCASShader.inc`)**: When TV scan mode is `GX2_TV_SCAN_MODE_1080P` and both Foreground Bucket (`GX2_TV_RENDER_1080`) and MEM1 fit checks succeed, `Renderer::GammaCorrect` switches to `mGammaCASPixelShader` (`gPixelShaderGammaCAS`) with `casSharpness = 0.38f` (`cas_params` uniform register 0) and `mTVUpscaleSampler`. Falls back to standard 720p gamma output if memory checks fail or TV output is not 1080p.

### 2. DualScreen Co-op (TV + GamePad) & UI/Touch Scaling
- **`source/game/core/Minecraft.cpp` / `.hpp`**, **`CConsoleMinecraftApp.cpp` / `.hpp`**, **`CMinecraftApp.cpp` / `.hpp`**, **`GameSettings.cpp` / `.hpp`**, **`Gui.cpp`**, **`GameRenderer.cpp` / `.hpp`**, **`LevelRenderer.cpp`**:
  - Adds `eGameSetting_SeparateGamePad` (`GetSeparateGamePadEnabled` / `SetSeparateGamePadEnabled`) exposed in `source/game/ui/UIScene_SettingsListMenu.cpp` (`SeparateGamePadCheckbox`).
  - Assigns the GamePad player via `Minecraft::findSeparateGamePadPlayer()` / `getSeparateGamePadPlayer()` in local co-op so Player 1 renders full-screen on TV and the GamePad player renders an independent 3D view and HUD on the 854x480 DRC.
  - Updates `CMinecraftApp::UsesSplitScreenLayout()` and 45+ `source/game/ui/UIScene_*.cpp` scenes so 2-player DualScreen sessions use full-screen UI movies instead of split-screen layouts.
- **`source/game/core/ConsoleUIController.cpp` / `.hpp`**, **`source/game/ui/fui.cpp` / `.hpp`**, **`fuiRenderNode.cpp`**, **`UIScene.cpp`**, **`UIScene_HUD.cpp`**, **`UIScene_ContainerMenu.cpp` / `.hpp`**:
  - `ConsoleUIController::GetGamePadSceneTransform()` applies scene-appropriate GamePad UI scaling (`1.14f` to `1.35f`) through `fui::render(...)` (`m_renderScaleX` / `m_renderScaleY`).
  - `ConsoleUIController::TransformGamePadTouch()` maps DRC touch input coordinates into the scaled UI scene space.
- **`source/platform/wiiu/CProfile.cpp`**, **`MiiData.cpp`**:
  - Player UID and Mii/profile integration adjustments for DRC controller quadrants (`IsPadDRCController`).

### 3. Hardware-Split 2P Miles/AX Audio
- **`source/vendor/MilesMem.cpp`**, **`source/game/client/audio/SoundEngine.cpp` / `.hpp`**, **`PlatformSoundEngine.hpp`**, **`PlatformSoundEngineImpl.cpp` / `.hpp`**, **`FalloffGraph.hpp`**:
  - **Dual 3D listeners**: `SoundEngine` tracks separate TV and GamePad listener poses (`m_listeners[m_tvListener]` and `m_listeners[m_gamePadListener]`), rotating each output's sound source into the shared Miles origin listener and routing per-sample `outputToDRC` and `separateOutputs` flags.
  - **Hardware TV/DRC mix isolation**: `MilesMem.cpp` masks TV (`iLeftRow <= MERGE_DRC_DOWNMIX_ROW`) vs. DRC (`iLeftRow > MERGE_DRC_DOWNMIX_ROW`) rows per sample when `separateOutputs` is active, and forces `fWet = ZERO` on the shared legacy reverb bus so TV and GamePad audio do not bleed across outputs.
  - **Dual music streams & Core 2 AX init**: `PlatformSoundEngineImpl::init` runs `AXInit()` on Core 2 (`pAXInitThread->SetProcessor(2)`) and maintains paired music/jukebox streams (`m_pStream` for TV, `m_pStreamDRC` for GamePad) with synchronized playback and independent 3D/volume updates.

### 4. Runtime Heap, Storage, and Build/Packaging Toolchain
- **`source/platform/wiiu/Main.cpp`**:
  - `__preinit_user` acquires the maximum contiguous MEM2 arena from `coreinit`'s default `MEMExpHeap`, replaces `MEMAllocFromDefaultHeap`, `MEMAllocFromDefaultHeapEx`, and `MEMFreeToDefaultHeap` with the C runtime (`dlmalloc` via `malloc`/`memalign`/`free`), and routes `OSDynLoad_SetAllocator` through it.
- **`source/platform/wiiu/CStorage.cpp` / `.hpp`**:
  - `nn::save` storage management with `51000000` (~51 MB) save initialization parameter in `Main.cpp`, `SAVE_DATA_QUOTA = 0x1E000000` (480 MiB total save quota), and `m_maxSaves = 99`.
- **`tools/prepare.py`**, **`tools/package.py`**, **`tools/build/Dockerfile`**, **`tools/redhills/cafe.ld`**, **`tools/redhills/sources.py`**, **`tools/redhills/runtime/cafe_start.c`**, **`tools/rpx/elf2rpx.py`**:
  - RedHills Clang 19 + LLVM 22 (`ld.lld`, `llvm-ar`, `llvm-nm`) + devkitPPC/WUT build, linker script, startup runtime, ELF-to-RPX conversion, and title packaging scripts.

## How to Apply & Build

### Prerequisites
- Upstream [`mcwiiu-reconstructed`](https://github.com/Jacobwasbeast/mcwiiu-reconstructed) checkout (including its `source/nn/ffl` git submodule).
- Legal, decrypted Wii U dumps of **Minecraft: Wii U Edition** base game and **Update v688** from the same region (`00050000101D9D00` / `0005000E101D9D00` US, or `00050000101D7500` / `0005000E101D7500` EU).
- Docker (for the RedHills Clang 19 / LLVM 22 / devkitPPC + WUT container) and Python 3.8+.

### 1. Clone Upstream and Apply Overlay
```bash
git clone --recurse-submodules https://github.com/Jacobwasbeast/mcwiiu-reconstructed.git
git clone https://github.com/Nikita56792/minecraft-wiiu-dualscreen.git

cp -R minecraft-wiiu-dualscreen/source/* mcwiiu-reconstructed/source/
cp -R minecraft-wiiu-dualscreen/tools/*  mcwiiu-reconstructed/tools/
cd mcwiiu-reconstructed
```

### 2. Extract Required Retail Shaders and Assets Locally
```bash
python3 tools/prepare.py --base /path/to/base-dump --update /path/to/update-v688-dump
```
This extracts the 8 generated `.inc` files (`RendererShaders.inc`, `MiiIconDefaultShader.inc`, `MiiIconExtShader.inc`, `MonitoringCryptoKeys.inc`, `PeadSjisCodeTable.inc`, `PeadSjisIndexTable.inc`, `PeadFloatDigitTable.inc`, `NexAccessKey.inc`) into `source/platform/wiiu/shaders/` and prepares `assets/` locally without touching `GammaCASShader.inc`.

### 3. Compile `Minecraft.Client.rpx`
```bash
python3 tools/build.py
```

### 4. Package for Cemu / Wii U (`.wuhb` or WUP)
- **Title folder (Cemu / SDCafiine / WUP)**:
  ```bash
  python3 tools/package.py --update /path/to/update-v688-dump --copy
  ```
  Produces `build/title/` (`code/Minecraft.Client.rpx`, `code/app.xml`, `code/cos.xml`, `meta/`, `content/`), which can be launched in Cemu, installed via WUP packaging (`nuspacker`), or packed into a `.wuhb` bundle with `wuhbtool` (devkitPro/wut) from the built RPX and prepared content/meta files.

## Known Constraints & Hardware Notes

- **Local co-op only for DualScreen**: `Minecraft::findSeparateGamePadPlayer()` enables separate GamePad rendering only when `SeparateGamePad` is enabled, a local game is active (`IsLocalGame()`), and `Renderer::CanRenderSeparateGamePad()` succeeds.
- **1080p CAS fallback**: 1080p CAS activates only when the console/emulator TV scan mode is `GX2_TV_SCAN_MODE_1080P` and both the 1080p Foreground Bucket scan buffer and 22 MB MEM1 reserved block fit all required TV + DRC surfaces; otherwise the renderer transparently falls back to 720p.
- **Reverb in split-audio mode**: When TV and GamePad audio outputs are split (`separateOutputs == true`), the shared Miles reverb bus is muted (`fWet = ZERO`) to prevent cross-player audio bleed between TV speakers and the GamePad.
- **No copyrighted assets or keys**: Users must provide their own Update v688 dump to run `tools/prepare.py` and `tools/package.py`.

## Parhelio Links & Support

- **Website:** [parhelio.ru](https://parhelio.ru) (RU/CIS) · [global.parhelio.ru](https://global.parhelio.ru) (Global)
- **Documentation:** [Minecraft: Wii U Edition DualScreen (RU)](https://parhelio.ru/docs/games/minecraft/) · [EN](https://parhelio.ru/docs/en/games/minecraft/)
- **Parhelio Launcher (All-in-One BYOA):** [parhelio.ru/#launcher](https://parhelio.ru/#launcher) · [GitHub](https://github.com/Nikita56792/parhelio-launcher)
- **Standalone Wii U Builder (GUI & CLI):** [Nikita56792/parhelio-builders](https://github.com/Nikita56792/parhelio-builders)
- **Support / Donate:** [Boosty](https://boosty.to/parhelios/donate) · [ЮMoney](https://yoomoney.ru/to/4100119696403242)
- **Contact:** [help@parhelio.ru](mailto:help@parhelio.ru)

Independent project, not affiliated with Nintendo or original rights holders.

## License

Released under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).

This software is provided **"AS IS"**, without warranty of any kind, express or implied. The entire risk as to the quality, performance, and use of the software is with you (see Sections 15–16 of [LICENSE](LICENSE)).
