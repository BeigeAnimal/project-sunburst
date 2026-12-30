WIP: NOT EVERYTHING HERE IS ACCURATE
# Project Sunburst

An unofficial native Windows PC (x64) version of **Crackdown 2** (Xbox 360, 2010), built by static recompilation.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>
<a href="https://discord.gg/NTYJsw4YtG"><img alt="Join our Discord" src="https://img.shields.io/badge/Discord-Join%20Server-5865F2?style=for-the-badge&logo=discord&logoColor=white" height="48"></a>

## 1. Overview

- **Original Game & Platform:** *Crackdown 2* (Xbox 360, 2010)
- **Target Platform & Architecture:** Windows 10 / 11 (x64)
- **Approach:** Ahead-of-time static recompilation built on the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (`sdk/`, v0.15.0) with a native DirectX 12 renderer (`XenosRecomp` shader translation + custom D3D12 backend) — not a runtime emulator.
- **Status:** Playable v0.3.1 (active development)
- **Main Goals & Key Features:**
  - **High-resolution DirectX 12 rendering:** Auto (matches selected monitor), 480p, 720p, 1080p, 1440p, and 4K internal resolution; Monitor selection; Display Mode (Fullscreen, Borderless, Windowed); Aspect Ratio presets (Auto, 4:3, 16:9, 16:10, 21:9, 32:9); and FOV scaling (90%–130%).
  - **High frame rate with original simulation timing:** Auto (matches selected monitor), 30 / 60 / 90 / 120 / 144 / 165 / 240 FPS, or Uncapped, plus VSync toggle — backed by a measured simulation clock (`sim_game_clock`) that keeps gameplay, physics, and distant crowd/NPC movement at original 30 Hz speed.
  - **Visual enhancements:** Pre-HUD temporal Anti-Aliasing (**DLAA** on NVIDIA RTX GPUs, **XeSS AA** via Intel XeSS SDK, and **FSRAA**, preventing HUD ghosting) plus **FXAA** and **SMAA**; AMD FidelityFX RCAS **Sharpness**; Ambient Occlusion (**SSAO**, **CACAO**, **HBAO+**); configurable shadow resolution, shadow distance (1x–4x), anisotropic filtering (up to 16x), and increased render distance (1x–8x, including agility/hidden/renegade orbs, races, and stunt jumps).
  - **Modern input:** Full Xbox/PlayStation controller support alongside native **Keyboard & Mouse** controls (raw mouse input, mouse smoothing, aim acceleration toggle, X/Y inversion, aim/crouch hold-or-toggle, controller Y inversion, and a custom in-game cursor for menus and map navigation).
  - **Controller-friendly launcher & extras:** Standalone launcher (`ProjectSunburst.exe`) with guided game/TU/DLC setup (including ZIP and recursive subfolder DLC import), in-launcher GitHub updates, RecompLauncher integration (`recomplauncher.json`), save profiles, and experimental [Archipelago](https://archipelago.gg) multiworld randomizer support.

---

## 2. Legal / Game Files

> **Important:** Project Sunburst is an unofficial fan project and is not affiliated with or endorsed by Microsoft, Xbox Game Studios, or Ruffian Games. **No copyrighted game files, assets, or generated code are included in this repository.** You must supply your own legally obtained copy of the game, title update, and optional DLC.

### Supported Game Files & Checksums

All recompilation addresses target the **Title Update 0.0.5.1** patched binary (the update is a full rebuild, so disc-only addresses differ). The title update is required to run.

| Item                                  | Format / Region                                                                                     | Expected File / Checksum                                                                                                       |
| ------------------------------------- | --------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------ |
| **Base Game**                         | World multi-language disc ISO (XGD2, 99 files)                                                      | `default.xex` SHA-256: `8959c449e382661d29b8ea479c685f506cd5bd3eca40b3d73a51cc10f281069f`                                      |
| **Title Update 0.0.5.1** *(required)* | STFS package (`TU_16L625S_...` from `Content\0000000000000000\4D5308BC\000B0000`, media `18B6CD67`) | `default.xexp` SHA-256: `a5e49fc1ff7f6f65e6f95a7b5c4b9392bb9e38674d1237ac0e2f0149d05929d7` (patches XEX `0.0.0.1` → `0.0.5.1`) |
| **DLC** *(optional)*                  | Xbox 360 STFS packages (Title ID `4D5308BC`, content type `00000002`)                               | Toy Box Pack (`toyboxpack`), Deluge Pack (`delugepack`), Pre-Order Armor (`preorderarmor`)                                     |

---

## 3. Requirements & Dependencies

### Running the Game (Windows)

- **OS:** Windows 10 or Windows 11 (64-bit)
- **CPU:** x64 processor with AVX2 and FMA3 support
- **GPU:** DirectX 12 capable GPU (NVIDIA RTX GPU required for DLAA; Shader Model 6.4 capable GPU required for Intel XeSS AA; other GPUs fall back to SMAA or can use FSRAA / FXAA / SMAA)
- **Runtime:** [Microsoft Visual C++ x64 Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe)

### Building from Source (Windows)

- **OS:** Windows 10 / 11 (x64) with **Developer Mode** enabled (required for SDK symlinks)
- **Toolchain:** Visual Studio 2022+ (x64 C++23 build tools), LLVM/Clang (Clang 20+ / Visual Studio LLVM toolset), CMake 3.25+, Ninja
- **Scripting:** Python 3.11+ (for `tools/` extraction, manifest generation, and setup scripts)
- **Bundled / Submodule Dependencies:**
  - `sdk/` — [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (v0.15.0, with local patches in `patches/sdk/`)
  - `thirdparty/XenosRecomp/` — Xbox 360 Xenos shader recompiler
  - `thirdparty/rexglue_guide/` — [RexLiveless](https://github.com/SolarCookies/RexLiveless) Guide overlay submodule
  - `thirdparty/DLSS/` — NVIDIA DLSS / NGX SDK headers
  - `thirdparty/xess/` — Intel XeSS SDK headers and `libxess.dll` (optional at runtime; dynamically loaded)

---

## 4. Building from Source

1. **Clone the repository with submodules:**

   ```bash
   git clone --recursive https://github.com/BeigeAnimal/project-sunburst.git
   cd project-sunburst
   ```

2. **Apply SDK patches and build/install the ReXGlue SDK:**

   ```bash
   tools/apply-sdk-patches.sh
   ```

   Then build and install `sdk/` (see `build-sdk.bat` and `docs/playbook.md`).

3. **Configure and build Crackdown 2 (Release):**

   Using the helper script:

   ```bat
   build-cd2.bat
   ```

   Or manually from `crackdown2/` in a Visual Studio x64 Developer Command Prompt (with LLVM/Clang on `PATH`):

   ```bat
   cd crackdown2
   cmake --preset win-amd64-release -DCMAKE_PREFIX_PATH="%CD%\..\sdk\out\install\win-amd64"
   cmake --build --preset win-amd64-release
   ```

   The compiled binary is written to:
   `crackdown2/out/build/win-amd64-release/ProjectSunburst-Game.exe`

   

## 5. Setup & Running

### Option A: Using the Standalone Release Package & Launcher (Recommended)

1. Download `ProjectSunburst-Windows-0.3.1.zip` from the [Releases](https://github.com/BeigeAnimal/project-sunburst/releases) page and extract the **entire** archive into a writable folder (e.g., `Documents\Crackdown2`, not `Program Files`).
2. Run `ProjectSunburst.exe` (the game executable lives in `cd2\ProjectSunburst-Game.exe` next to it).
3. Complete the guided first-run setup:
   - **Install Game:** Select your Crackdown 2 World ISO or extracted game folder.
   - **Install Title Update:** Select your Title Update 0.0.5.1 STFS package (`TU_16L625S_...`).
   - **Install DLC (optional):** Select your DLC folder or ZIP archive (subfolders are searched automatically). DLCs are stored in `<game_folder>\dlc\` as `delugepack`, `preorderarmor`, and `toyboxpack` and synced automatically on launch.
4. Once status shows **Ready to play**, press **PLAY**.

### Option B: Manual Game Extraction & Direct CLI Launch

From the repository root:

```bat
python -I tools/xiso_extract.py "<disc>.iso" game
python -I tools/stfs_extract.py "<title update package>" tu
copy tu\default.xexp game\
xcopy /E tu game\TU\
```

Optional DLC installation: place your DLC packages in `cd2\dlc\` (`delugepack`, `preorderarmor`, `toyboxpack`) or install via `tools/install_dlc.py`.

Launch from `crackdown2/out/build/win-amd64-release/`:

```bat
ProjectSunburst-Game.exe --title.game_root=<path-to-game> --title.update_root=<path-to-tu>
```

Writable data (saves, `graphics.ini`, `kbm_settings.ini`, and shader cache) defaults to `Documents\crackdown2`, or `userdata\` next to the exe when `portable.txt` is present. When launched via RecompLauncher, `RECOMPLAUNCHER_DATA` takes precedence over both.

### Configuring Graphics, Audio & Controls

- **In-Game Display Menu:** Monitor (Monitor 1–4), Display Mode (Fullscreen / Borderless / Windowed), Resolution (Auto / 480p / 720p / 1080p / 1440p / 4K), Aspect Ratio (Auto / 4:3 / 16:9 / 16:10 / 21:9 / 32:9), FOV (90%–130%), Refresh Rate (Auto / 30 / 60 / 90 / 120 / 144 / 165 / 240 / Uncapped), VSync (Off / On), Gamma, and HUD Opacity.
- **In-Game Graphics Menu:** Draw Distance (Default 1x / 2x / 4x / 6x / 8x), Shadow Resolution (Default / Xbox 1x / 2x / 3x / 4x), Shadow Distance (Default 1x / 1.5x / 2x / 3x / 4x), Ambient Occlusion (Off / SSAO / CACAO / HBAO+), Anisotropic Filtering (Xbox / 2x / 4x / 8x / 16x), Anti-Aliasing (Off / FXAA / SMAA / DLAA / FSRAA / XeSS AA), and Sharpness (Off / 20%–100%).
- **In-Game Controls Menu:** Opens a submenu with separate **Controller** (including Y inversion) and **Keyboard & Mouse** settings (raw mouse input, mouse smoothing, aim acceleration toggle, X/Y inversion, and Hold/Toggle modes for Aim and Crouch).
- **Audio & Saves:** In-game audio options are available through the standard pause/options menu. Save profiles and Archipelago multiworld settings (`archipelago/crackdown2/docs/setup_en.md`) are managed through the launcher.

---

## 6. Known Issues & Roadmap

### Known Issues

- **Visual edge cases:** Minor shading differences vs. Xbox 360 hardware remain in some areas (e.g., certain ledge shadows and distant shadow cascade transitions).
- **Keyboard & Mouse button prompts:** Kenney CC0 outline prompts are in progress; some HUD/menu/world contexts still show Xbox bumper/face button icons (`LB`/`RB`, `X`/`Y`/`B`).

### Roadmap

- Finish native Keyboard & Mouse button prompt replacement and alignment across all HUD, menu, and world contexts.
- Continued visual parity fixes and CPU/GPU performance optimizations.

---

## 7. Credits & License

### License

This project's source code is licensed under the **BSD 3-Clause License** — see [LICENSE](LICENSE) for details (`Copyright (c) 2026, Jerrod (Unowa001)`). Third-party submodules and SDK components retain their respective licenses.

### Credits

- **Original Game:** Ruffian Games / Microsoft Game Studios (*Crackdown 2*, 2010).

- **Upstream Crackdown 2 Recomp & Crackdown Recomp:** Jerrod (`Unowa001`) and `pacific-city-recompiled` contributors.

- **Tooling & Libraries:**

  - [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) & Xenia
  - `XenosRecomp` (shader recompilation)
  - [RexLiveless](https://github.com/SolarCookies/RexLiveless) (`thirdparty/rexglue_guide/`)
  - NVIDIA DLSS / NGX SDK (`thirdparty/DLSS/`)
  - Intel XeSS SDK (`thirdparty/xess/`)
  - Kenney Input Prompts (CC0 1.0, `crackdown2/assets/prompts/kbm/LICENSE_KENNEY_CC0.txt`)
