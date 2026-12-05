# StrangleholdRecomp

[English](README.md) | [Deutsch](README_de.md)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A **strictly Clean-Room native PC recompilation** of the Xbox 360 version of *John Woo Presents Stranglehold* (Unreal Engine 3, Title ID `4D5707D2`), built on the **ReXGlue SDK v0.12.0** (PowerPC → native C++23).

---

## Legal Notice (Clean-Room & Bring Your Own Game)

> **IMPORTANT:** This repository contains **zero copyrighted game files, original binaries (`default.xex`), game assets (`.iso`, `.xxx`, `.bik`, `.xma`, `Coalesced.ini`, localization packs), or recompiled C++ code (`generated/`).**

- All code in this repository is independently developed Clean-Room host, configuration, validation, UI, and hook code.
- To build and play *StrangleholdRecomp*, **you must provide your own legally owned Xbox 360 copy of *Stranglehold*** (as an `.iso` disc image or a locally extracted folder).
- Static recompilation (`rexglue codegen`) and asset mounting happen exclusively on your local machine.

---

## Current Features

- **Native x64 PC Executable (Windows & Linux / Steam Deck):**
  - **Windows x64:** D3D12 / Vulkan Xenos GPU backend, SDL3 audio/UI/input, persistent shader/pipeline cache.
  - **Linux x86_64 / Steam Deck (SteamOS):** Native **Vulkan 1.3** + **SDL3** audio/gamepad/Steam Input support, `glibc 2.35` baseline, `$ORIGIN:$ORIGIN/lib` self-contained RPATH layout, portable or XDG (`~/.local/share/StrangleholdRecomp`) data paths, and case-insensitive asset/config resolution on `ext4`.
- **Clean-Room Asset Management (BYOG):**
  - Automatic Windows setup wizard on first launch or manual configuration via `config.toml`.
  - Supports **direct ISO mounting** (`mount_mode = "disc_image"` via ReXGlue GDFX provider — no 6.7 GiB duplicate needed) as well as **full local extraction** (`mount_mode = "extract"`).
  - Structural validation + **SHA-256 checksum verification** for `default.xex`.
- **Portable App & RecompLauncher Integration (`StrangleholdRecomp.exe` / `StrangleholdRecomp`):**
  - Clean-Room wrapper with zero game assets (no repository clone and no Python required for end users).
  - Supports **RecompLauncher Easy Setup** (`recomplauncher.json` with automatic `--prepare` / `--play`, launcher settings for resolution, 60 FPS, and language, plus save/log management) on both **Windows** and **Linux / Steam Deck**, as well as a standalone Windows GUI builder.
  - Automatically installs missing C++ build tools (**Visual Studio Build Tools** on Windows, **LLVM/Clang**, **CMake**, **Ninja**) and downloads **ReXGlue SDK v0.12.0** if needed, validates your ISO, recompiles `stranglehold` locally, and sets up `config.toml`.
- **In-Game Settings Menu (`F2`, press `B` on controller to close):**
  - Live FPS & frame-time display.
  - **Frame Rate Toggle:** `Original (30 FPS)` ↔ `60 FPS` (including a targeted UE3 `FEngineLoop::Tick` timing hook).
  - **Resolution Multiplier:** `1x (720p)`, `2x (1440p)`, `3x (4K)`, `4x (5K)` with a one-click restart button.
  - **Language Selector:** `English (En)`, `Français (Fr)`, `Deutsch (De)`, `Español (Es)`, `Italiano (It)` with a one-click restart button.

---

## Quick Start for End Users: RecompLauncher or Portable Release

The easiest way to build and play *StrangleholdRecomp* locally from your own ISO is via **[RecompLauncher](https://recomplauncher.com)** or the portable releases on **GitHub Releases** (`StrangleholdRecomp-*-Windows-x64.zip` for Windows, `StrangleholdRecomp-*-Linux-x86_64.tar.gz` for Linux / Steam Deck):

### Prerequisites
1. **RecompLauncher** (recommended) **or** the extracted release archive (`StrangleholdRecomp.exe` on Windows / `StrangleholdRecomp` on Linux + `recomplauncher.json` — zero game files).
2. **Your own Xbox 360 ISO** (or locally extracted folder) of *Stranglehold*.
3. **C++ Build Tools & ReXGlue SDK (automatic):**
   - On Windows, missing **Visual Studio Build Tools (C++ workload)**, **LLVM/Clang**, **CMake**, **Ninja**, and **ReXGlue SDK v0.12.0** are installed/downloaded automatically during setup (a Windows UAC prompt may appear once).
   - On Linux / Steam Deck, `StrangleholdRecomp` caches portable **CMake**, **Ninja**, **LLVM/Clang**, and **ReXGlue SDK v0.12.0 (`linux-amd64`)** under `{data}/cache/` and limits parallel compile jobs based on available RAM. On read-only SteamOS without `/usr/include/stdio.h`, set `STRANGLEHOLD_LINUX_SYSROOT` to a portable x86_64 glibc/libstdc++ sysroot.

### Using RecompLauncher (Windows & Linux / Steam Deck — Recommended)
1. Install *StrangleholdRecomp* in **RecompLauncher** (or add the extracted release folder via *Developer Tools → Add a build*).
2. Select your Xbox 360 `.iso` file (or extracted game folder) in Easy Setup.
3. RecompLauncher automatically runs `StrangleholdRecomp --prepare`, downloads the ReXGlue SDK if needed, recompiles `stranglehold` locally into `recompdata`, and lets you click **Play** (with native **Vulkan 1.3** and **SDL3 / Steam Input** on Steam Deck) as well as configure resolution, frame rate, and language directly in the launcher.

### Without a Launcher (Windows Standalone GUI)
1. Extract `StrangleholdRecomp-*-Windows-x64.zip` and run **`StrangleholdRecomp.exe`**.
2. Under **1. Stranglehold ISO / Folder**, select your Xbox 360 `.iso` file (or extracted game folder).
3. Leave **2. ReXGlue SDK** empty to download the SDK automatically (or browse to an existing local SDK directory).
4. Optionally choose **Install Directory**, **ISO Mode** (*Direct ISO* recommended), **Language**, **Resolution** (`720p`–`5K`), and whether to create a **Desktop shortcut**.
5. Click **Install & Build**. The builder validates your ISO (SHA-256), extracts `default.xex` locally for `rexglue codegen`, compiles the Release build of `stranglehold.exe` (approx. 3–5 minutes), and installs everything ready to play including `config.toml` and runtime DLLs.
6. Afterwards, click **Launch Game** or use the Desktop shortcut.

### Without a Launcher (Linux / Steam Deck Standalone CLI)
```bash
tar -xzf StrangleholdRecomp-*-Linux-x86_64.tar.gz
./StrangleholdRecomp --prepare --game /path/to/Stranglehold.iso --data ./recompdata
./StrangleholdRecomp --play --game /path/to/Stranglehold.iso --data ./recompdata
```

---

## Manual Build from Repository (Developers)

1. **ReXGlue SDK `v0.12.0`** (e.g. installed at `C:\Rexglue` or `D:\Rexglue`).
2. **LLVM / Clang** (`clang++` targeting `x86_64-pc-windows-msvc`, Clang 22+ recommended).
3. **Visual Studio Build Tools** (MSVC CRT/STL, Windows 10/11 SDK, CMake ≥ 3.25, Ninja).
4. **Python 3.10+** (for local helper scripts).
5. **Your own Xbox 360 ISO** (or extracted files) of *Stranglehold*.

---

## Step-by-Step Build Guide

### 1. Set the ReXGlue SDK environment variable
Point `REXGLUE_SDK` to your local ReXGlue installation directory (PowerShell):

```powershell
$env:REXGLUE_SDK = "C:\Path\to\Rexglue"
```

### 2. Extract `default.xex` locally for `rexglue codegen`
Extract `default.xex` from your own ISO into the gitignored `local_game_data/` directory:

```powershell
python tools/extract_game_data.py --iso "C:\Path\to\Stranglehold.iso" --out local_game_data --xex-only
```

*(Alternatively, pass `--full` to extract all game files locally into `local_game_data/`.)*

### 3. Configure & Build (Release recommended)
The Clean-Room build script automatically initializes `vcvars64`, CMake, Ninja, and Clang, then runs `rexglue codegen` (outputting to gitignored `generated/default/`) and the C++ build:

```powershell
# Configure CMake once:
python tools/build.py --configure-only

# Build optimized Release binary (recommended for full performance):
python tools/build.py --build-only --config Release -j 6
```

*(Alternatively, run CMake directly in a VS Developer Shell with Clang on `PATH`: `cmake --preset win-amd64 -DREXGLUE_SDK_DIR=<path>` and `cmake --build --preset win-amd64-release`.)*

The compiled binary will be placed at:
`out/build/win-amd64/Release/stranglehold.exe`

### 4. Run the Self-Test (Optional)
Verifies Clean-Room BYOG asset validation and error handling (and optionally validates your local ISO when `STRANGLEHOLD_GAME_PATH` is set):

```powershell
$env:STRANGLEHOLD_GAME_PATH = "C:\Path\to\Stranglehold.iso"
.\out\build\win-amd64\Release\stranglehold_asset_selftest.exe
```

### Linux (x86_64 / Steam Deck) Developer Build
1. Install **ReXGlue SDK `v0.12.0` (`linux-amd64`)**, **Clang 20+** (`clang++` + `lld`), **CMake ≥ 3.25**, **Ninja**, and **Python 3.10+**.
2. Extract `default.xex`, configure, and build Release:
   ```bash
   export REXGLUE_SDK=/path/to/rexglue-sdk
   python3 tools/extract_game_data.py --iso /path/to/Stranglehold.iso --out local_game_data --xex-only
   python3 tools/build.py --preset linux-amd64 --config Release -j 4
   ./out/build/linux-amd64/Release/stranglehold_asset_selftest
   ```
3. To build only the Clean-Room Linux wrapper and package a self-contained Steam Deck archive (`$ORIGIN:$ORIGIN/lib` RPATH + `readelf`/`ldd` verification):
   ```bash
   python3 tools/build.py --installer-only --config Release
   bash scripts/package_linux.sh --binary out/build/ci-installer/Release/StrangleholdRecomp --version dev
   ```

---

## End-User Guide (Using Your Own Game Files)

### Option A: Guided Setup Wizard (Recommended)
1. Launch `stranglehold.exe`.
2. If no `config.toml` exists yet, the setup dialog opens automatically:
   - Select either your **Xbox 360 `.iso` file** or an **already extracted Stranglehold folder**.
   - For an ISO, choose between **direct ISO mount** (`disc_image`, fast & space-saving) or **full extraction** (`extract`).
3. The application validates your files and saves the configuration to `config.toml` next to `stranglehold.exe`.

### Option B: Manual `config.toml`
Copy [config.toml.example](config.toml.example) as `config.toml` next to `stranglehold.exe` and update `source_path`:

```toml
[assets]
source_path = "C:/Path/to/your/Stranglehold.iso"
data_dir = "./local_game_data"
mount_mode = "disc_image"  # "disc_image" or "extract"

[gameplay]
fps_mode = "original"      # "original" (30 FPS) or "60" (60 FPS)
language = "en"            # "en", "fr", "de", "es", "it"
resolution_scale = 1       # 1 = 720p, 2 = 1440p, 3 = 4K, 4 = 5K
```

### Useful CLI Flags & Hotkeys
- **`F2` (in-game):** Opens/closes the Settings menu (toggle `Original` / `60 FPS` live, choose resolution multiplier `720p`–`5K` and language `En`/`Fr`/`De`/`Es`/`It`).
- `--game-path "<path>"` / `--game "<path>"`: Overrides `source_path` for the current launch.
- `--config "<path>"`: Uses a custom `config.toml` path.
- `--data "<path>"`: Redirects user saves, logs, shader cache, and `config.toml` into `<path>` (also honored via `RECOMPLAUNCHER_DATA`).
- `--check-assets`: Validates the configured game files without launching the game.
- `--no-wizard`: Disables the GUI setup dialog (exits with guidance if files are missing).

---

## Further Documentation
- [ARCHITECTURE.md](ARCHITECTURE.md) — Clean-Room architecture, directory layout & phase plan
- [ANALYSIS_LOG.md](ANALYSIS_LOG.md) — Static ReXGlue analysis results (`104,222` functions, `240` imports)
- [ROADMAP.md](ROADMAP.md) — Open items & planned improvements
