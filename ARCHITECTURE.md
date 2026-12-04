# StrangleholdRecomp — Projektarchitektur & Phasenplan

> **Status:** Bestandsaufnahme & Architektur-Entwurf (vor Projektinitialisierung)  
> **Ziel:** Clean-Room-konforme native PC-Rekompilierung von *John Woo Presents Stranglehold* (Xbox 360, Unreal Engine 3) auf Basis von **ReXGlue SDK v0.12.0** (PowerPC → natives C++).

---

## 1. Clean-Room-Grundsätze & Rechtliche Abgrenzung

Dieses Repository enthält **ausschließlich** eigenständig entwickelten Clean-Room-Code, Build-Skripte, Konfigurations-Manifeste (Adressen/Signaturen/Hooks ohne Originalcode) und Dokumentation.

**Strikte Ausschlüsse (dürfen niemals im Git-Repository oder in verteilten Binaries landen):**
- Keine Original-Binaries (`default.xex`, `$SystemUpdate`-Dateien, etwaige DLLs/XEXs).
- Keine Original-Assets (`.iso`, `.xxx`, `.upk`, `.bik`, `.xma`, `.ini` wie `Coalesced.ini`, Lokalisierungsdateien `.ger`/`.eng`/`.fra`/`.ita`/`.spa`/`.int`, Splash-Grafiken `.png`).
- Kein aus `default.xex` generierter C++-Code (`generated/`), keine extrahierten Spieldateien (`assets/`, `game/`, `extracted/`) und keine XEX-Dumps/Disassemblies.
- **BYOG (Bring Your Own Game):** Endnutzer und Entwickler stellen ihre eigene, legal erworbene *Stranglehold*-ISO oder lokal extrahierte Spieldateien bereit. Die Codegenerierung (`rexglue codegen`) sowie das Laden/Mounten der Assets erfolgen ausschließlich lokal auf dem Zielsystem.

---

## 2. Bestandsaufnahme der Ausgangslage

### 2.1 ReXGlue SDK (`D:\Rexglue`)
- **Version:** ReXGlue `v0.12.0` (`win-amd64`), kompiliert mit `Clang 22.1.8` (MSVC-ABI).
- **Lizenz:** SDK-Bibliotheken & Runtime stehen unter BSD-3-Clause; das CLI-Tool `rexglue.exe` nutzt GNU binutils PPC-Disassembler (GPLv2+), wird aber **nicht** in den Ziel-Host gelinkt.
- **CLI-Tool (`D:\Rexglue\bin\rexglue.exe`):**
  - `rexglue init` — Projekt-Scaffolding (`--project-name`, `--xex-path`, `--game-root`, `--scan-dll`).
  - `rexglue codegen` — Statische Analyse & PPC→C++-Codegenerierung auf Basis eines `<name>_manifest.toml` (inkl. `--depfile`, `--max_file_size_bytes`, Discovery-/Vtable-/EH-/SEH-/Jump-Table-Optionen).
  - `rexglue vfs dump <source> <destination>` — Extraktion von STFS-, SVOD- und **GDFX/XDVDFS-Containern (ISO)**.
  - `rexglue list shim` — 68 eingebaute SDK-Shims (File I/O, Heap, `XMemCpy`/`XMemSet`, String/UTF-16, Math, Windows Fibers).
- **Runtime-Module (dynamisch geladen & via `rexglue_configure_target` automatisch neben die EXE kopiert):**
  - Kern: `rexbase`, `rexppc`, `rexkernel`, `rexapp`, `SDL3`, `TracyClient`.
  - Provider-Module: `rexfilesystem`, `rexapu` + `rexapu-sdl3`, `rexhid` + `rexhid-sdl3` + `rexhid-xinput`, `rexui` + `rexui-sdl3`, `rexgpu` + `rexgpu-xenos-d3d12` / `rexgpu-xenos-vulkan` / `rexgpu-xenos-null`, `rexxam`, `rexxbdm`.
- **CMake-Integration (`D:\Rexglue\lib\cmake\rexglue\`):**
  - `find_package(rexglue 0.12.0 REQUIRED CONFIG)` (über `CMAKE_PREFIX_PATH=D:/Rexglue`).
  - `rexglue_project(<name> [OUTPUT_DIR generated])` — bindet `<name>_manifest.toml`, `generated/sources.cmake` und das `<name>_codegen`-Target an den Build.
  - `rexglue_setup_target(<target>)` — baut die Objektbibliothek `<name>_recompiled` inkl. PCH (`<prefix>_pch.h`), SEH-Flags (`-fasync-exceptions` unter Windows für Clang++), SSE4.1 (`-msse4.1`), Host-Allocator-Stub, Optimus-Export und Post-Build-DLL-Staging.
- **Toolchain-Anforderung:**
  - `Clang++` (GNU-Driver `clang++` mit MSVC-Target `x86_64-pc-windows-msvc`), da `rexglue_recomp_options.cmake` explizit `-fasync-exceptions` und `-gline-tables-only` im GNU-Flag-Format setzt.

### 2.2 Spieldaten (`D:\Stranglehold`)
- **Format:** XGD2 Xbox-360-ISO (`John Woo Presents Stranglehold (USA) (En,Fr,De,Es,It).iso`), Größe `7.835.492.352 Bytes` (~7,30 GiB).
- **Dateisystem:** Gültige XDVDFS/GDFX-Partition ab Offset `0x0FD90000` (Header `MICROSOFT*XBOX*MEDIA` bei `0x0FDA0000`, `root_sector=1783935`, `root_size=2048`).
- **Inhalt (963 Dateien, 19 Verzeichnisse, ~6,68 GiB Nutzdaten):**
  - `default.xex` (`20.398.080 Bytes` / ~19,45 MiB) — einzige ausführbare Datei (keine separaten Xbox-360-Title-DLLs).
  - `StrangleholdGame/CookedXenon/` — `878` Unreal-Engine-3-Pakete (`.xxx`, ~4.124,6 MiB).
  - `StrangleholdGame/Movies/` — `49` Bink-Videos (`.bik`, ~2.682,4 MiB) + `24` Untertitel-/Textdateien.
  - `StrangleholdGame/Config/Xenon/Cooked/Coalesced.ini` (`687.341 Bytes`) — konsolidierte UE3-Konfiguration.
  - `StrangleholdGame/Localization/` — 6 Sprachpakete (`.eng`, `.int`, `.fra`, `.ger`, `.ita`, `.spa`).
  - `Splash/` — 2 Splash-Bilder (`.png`).
  - `$SystemUpdate/` — Xbox-360-Systemupdate (wird von der Rekompilierung nicht benötigt).

### 2.3 Lokale Build-Umgebung
- **Vorhanden (aber teilweise nicht im Standard-`PATH`):**
  - Visual Studio Build Tools 2026 (`18.3.0`) unter `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools` mit:
    - MSVC `14.50.35717` (CRT/STL-Header & Linker)
    - CMake `4.1.2-msvc8` (`...\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`)
    - Ninja `1.12.1` (`...\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe`)
  - Windows 10/11 SDK (`10.0.26100.0`) unter `C:\Program Files (x86)\Windows Kits\10`.
  - LLVM / Clang `23.1.6` (`clang.exe`, `clang++.exe`, `clang-cl.exe`, `lld-link.exe`, Target `x86_64-pc-windows-msvc`) unter `C:\Program Files\LLVM\bin`.
  - Python `3.11.9` & Git `2.53.0` (im `PATH`).
- **Hinweise / Noch zu beachten:**
  - `CMake`, `Ninja` und `LLVM\bin` sind aktuell **nicht** im Benutzer-`PATH` eingetragen → Build über Developer-Shell (`VsDevCmd` / `vcvars64`) + `CMakePresets.json` mit expliziten Pfaden oder Ergänzung von `PATH` + `REXGLUE_SDK=D:\Rexglue`.
  - Die installierte Clang-Version (`23.1.6`) ist neuer als die SDK-Build-Version (`22.1.8`); unter Windows (MSVC-ABI) ist das in der Regel ABI-kompatibel, sollte aber in Phase 1 direkt durch einen Minimal-Build verifiziert werden.

---

## 3. Projektarchitektur & Strikte Trennung

### 3.1 Verzeichnisstruktur

```text
StrangleholdRecomp/
├── ARCHITECTURE.md                 # Dieses Dokument
├── CMakeLists.txt                  # Clean-Room Build-Definition (bindet ReXGlue SDK ein)
├── CMakePresets.json               # Reproduzierbare Ninja + Clang++ Presets (Debug/RelWithDebInfo/Release)
├── .gitignore                      # Restriktive Ausschlussliste (siehe Abschnitt 4)
├── stranglehold_manifest.toml      # ReXGlue Codegen-Manifest (Adressen, Shims, Hooks, Funktionsgrenzen)
│
├── src/                            # === 100% CLEAN-ROOM HOST- & RUNTIME-CODE ===
│   ├── main.cpp                    # Einstiegspunkt (rex::app::TitleApp / REX_TITLE_APP_MAIN)
│   ├── app/
│   │   ├── stranglehold_app.h/.cpp # App-Lifecycle, Asset-Pfad-Validierung, Startup-Checks, Overlay-UI
│   │   └── asset_loader.h/.cpp     # ISO (GDFX) vs. entpackter Ordner Mount-Logik & Integritätsprüfung
│   ├── config/
│   │   ├── user_config.h/.cpp      # Persistente Nutzerkonfiguration (Grafik, Input, Audio, Pfade)
│   │   └── defaults.toml.in        # Standard-Konfigurationsvorlage
│   ├── hooks/
│   │   ├── kernel_hooks.cpp        # Fehlende/angepasste Xbox-Kernel- & XAM-Exports (REX_EXPORT / REX_STUB)
│   │   ├── ue3_hooks.cpp           # UE3-spezifische Engine-Hooks (REX_HOOK / REX_DETOUR)
│   │   ├── bink_hooks.cpp          # Bink-Video-Wiedergabe / Timing / Skip-Hooks (falls erforderlich)
│   │   └── input_hooks.cpp         # Maus/Tastatur & XInput/SDL3-Controller-Anpassungen
│   └── patches/
│       ├── timing_patches.cpp      # Frametime / DeltaTime / Tequila-Time- & Physik-Stabilität
│       └── display_patches.cpp     # Auflösung, Seitenverhältnis (16:9 / Ultrawide), FOV, VSync
│
├── config/
│   └── symbols/                    # Clean-Room Symbol- & Funktionslisten (nur Namen/Adressen/Signaturen)
│
├── tools/                          # Clean-Room Hilfsskripte (z. B. lokaler ISO-Extraktor-Wrapper für XEX)
│   └── setup_local_assets.py       # Extrahiert lokal default.xex via rexglue vfs dump (optional)
│
├── docs/                           # Reverse-Engineering-Notizen, Funktions-Logs, bekannte Probleme
│
├── generated/                      # === LOKAL GENERIERT (NICHT IN GIT!) ===
│   ├── sources.cmake               # Automatisch von rexglue codegen erzeugt
│   ├── codegen.build.stamp
│   └── stranglehold_*.cpp/.h       # Rekompilierte PPC-Funktionen & PCH
│
├── local_game/                     # === LOKALE SPIELDATEIEN (NICHT IN GIT!) ===
│   └── (Syms/Extraktion, z. B. default.xex für codegen oder Symlink/Verweis auf D:\Stranglehold)
│
└── build/                          # === BUILD-ARTEFAKTE (NICHT IN GIT!) ===
```

### 3.2 Datenfluss & Trennung zur Build- und Laufzeit

```mermaid
flowchart LR
    subgraph UserLocal["Lokal beim Nutzer / Entwickler (NICHT in Git)"]
        ISO["Stranglehold ISO\n(z. B. D:\\Stranglehold\\*.iso)"]
        XEX["default.xex\n(lokal extrahiert für Codegen)"]
        GEN["generated/\n(Rekompilierter C++-Code)"]
    end

    subgraph CleanRoom["Git-Repository (100% Clean-Room)"]
        MAN["stranglehold_manifest.toml\n(Adressen, Shims, Boundaries)"]
        SRC["src/\n(TitleApp, Asset-Loader,\nHooks, Patches, Config)"]
        CMAKE["CMakeLists.txt +\nCMakePresets.json"]
    end

    subgraph SDK["Externes SDK (D:\\Rexglue)"]
        CLI["rexglue.exe\n(vfs dump / codegen)"]
        LIBS["ReXGlue Runtime DLLs\n(rexkernel, rexgpu-xenos-d3d12/vulkan,\nrexapu-sdl3, rexhid, rexfilesystem)"]
    end

    ISO -->|"rexglue vfs dump (einmalig lokal)"| XEX
    XEX --> CLI
    MAN --> CLI
    CLI -->|"codegen"| GEN

    GEN --> CMAKE
    SRC --> CMAKE
    LIBS --> CMAKE
    CMAKE --> EXE["StrangleholdRecomp.exe\n(lokales Build-Ergebnis)"]

    ISO -.->|"Runtime Mount:\nProviderType::kDiscImage\noder kHostDirectory"| EXE
```

### 3.3 Asset- & ISO-Loader-Design (`src/app/asset_loader`)
ReXGlue v0.12.0 bringt in `rex::filesystem` bereits native Unterstützung für sowohl entpackte Verzeichnisse (`ProviderType::kHostDirectory`) als auch GDFX-Disc-Images (`ProviderType::kDiscImage`) mit. Unser Clean-Room-Loader nutzt dies zweistufig:

1. **Build-Zeit (Entwickler / Self-Builder):**
   - `rexglue codegen` benötigt Zugriff auf `default.xex` (über `stranglehold_manifest.toml` bzw. lokalen Pfad in `local_game/default.xex`).
   - Ein kleines Clean-Room-Skript (`tools/setup_local_assets.py`) ruft bei Bedarf `rexglue vfs dump` auf, um aus der vom Nutzer angegebenen ISO lokal `default.xex` (oder das gesamte Image) in `local_game/` bereitzustellen.
2. **Laufzeit (`StrangleholdRecomp.exe`):**
   - Beim Start prüft `StrangleholdApp` (`REX_TITLE_APP_MAIN`), ob `title.game_root` auf eine gültige `.iso` (`kDiscImage`) oder einen entpackten Spielordner (`kHostDirectory` mit `StrangleholdGame/CookedXenon/`) zeigt.
   - Falls kein gültiger Pfad konfiguriert ist, zeigt die App einen sauberen Konfigurationshinweis / Dateiauswahldialog (über ReXGlue UI/ImGui) statt abzustürzen.
   - Alle Spielstände, Shader-Caches und Nutzer-Konfigurationen landen sauber getrennt im `user_root` / `cache_root` (`rex::PathSettings`).

---

## 4. Restriktive `.gitignore`-Spezifikation

Die folgende `.gitignore` ist verbindlicher Bestandteil des Repositories und verhindert zuverlässig das versehentliche Einchecken urheberrechtlich geschützter Dateien oder generierter Rekompilate:

```gitignore
# ==============================================================================
# 1. Generierter ReXGlue-Code (NIEMALS einchecken!)
# ==============================================================================
generated/
**/generated/
*.recomp.cpp
*.recomp.h
codegen.build.stamp
*.d

# ==============================================================================
# 2. Spieldateien, Disc-Images, Container & extrahierte Assets (Clean-Room!)
# ==============================================================================
# Verzeichnisse für lokale Spieldateien / Dumps
assets/
game/
local_game/
extracted/
dump/
dumps/
iso/
isos/
StrangleholdGame/
Splash/
$SystemUpdate/

# Xbox 360 Binaries, Images & Container
*.iso
*.xiso
*.xex
*.xex2
*.xbe
*.god
*.stfs
*.svod
*.gdfx
*.xcp
*.bin
*.img

# Unreal Engine 3 Pakete, Configs & Lokalisierung
*.xxx
*.upk
*.u
*.umap
*.tfc
*.pcc
*.udk
Coalesced.ini
*.eng
*.int
*.fra
*.ger
*.ita
*.spa

# Audio- & Video-Assets
*.bik
*.bk2
*.xma
*.xma2
*.xwb
*.xsb
*.xgs
*.wav
*.ogg
*.mp3
*.wma

# Reverse-Engineering-Datenbanken & Roh-Dumps
*.idb
*.i64
*.ghidra
*.gpr
*.gzf
*.bndb
*.asm
*.disasm

# ==============================================================================
# 3. Build-Artefakte, Caches & IDE-Dateien
# ==============================================================================
build/
out/
cmake-build-*/
.cache/
*.exe
*.dll
*.pdb
*.lib
*.exp
*.obj
*.o
*.ilk
*.log
user/
cache/
.vs/
.vscode/
*.user
*.suo
```

---

## 5. Phasenplan

### Phase 0: Repository-Grundgerüst & Build-Setup
- Anlage von `.gitignore`, `CMakeLists.txt`, `CMakePresets.json` (Ninja + `clang++` mit MSVC-Umgebung & `REXGLUE_SDK=D:\Rexglue`).
- Erstellung von `tools/setup_local_assets.py` zur lokalen Extraktion von `default.xex` aus der Nutzer-ISO via `rexglue vfs dump`.
- Verifikation der lokalen Toolchain (Clang 23.1.6 + MSVC 14.50 + Windows SDK 10.0.26100.0 + ReXGlue v0.12.0).

### Phase 1: XEX-Analyse & Erste Codegenerierung
- Initialisierung des ReXGlue-Manifests (`stranglehold_manifest.toml`) gegen die lokal extrahierte `default.xex`.
- Analyse der XEX-Importe (`xboxkrnl.exe`, `xam.xex`, ggf. XBDM), Funktionsgrenzen, Jump-Tables, Exception-Handler (C++ EH / SEH) und Vtables.
- Iteratives Verfeinern von `stranglehold_manifest.toml` (inkl. Aktivierung passender ReXGlue-Shims aus `rexglue list shim`), bis `rexglue codegen` sauber durchläuft.
- Erstes Kompilieren & Linken von `StrangleholdRecomp.exe` (Ziel: fehlerfreier Build).

### Phase 2: Boot-Bring-up & UE3-Initialisierung
- Implementierung von `StrangleholdApp` (`src/main.cpp`, `src/app/asset_loader.cpp`) mit Mounten der Stranglehold-ISO (`kDiscImage`) oder des extrahierten Verzeichnisses (`kHostDirectory`).
- Erster Startversuch mit aktiviertem ReXGlue-Logging (`--log-level=debug`).
- Schrittweise Behebung fehlender Kernel-/XAM-Imports (`src/hooks/kernel_hooks.cpp`), Threading-/Fiber-Probleme und Speicherlayout-Konflikte, bis UE3 `Coalesced.ini` und die ersten `CookedXenon/*.xxx`-Pakete lädt.

### Phase 3: Grafik (Xenos → D3D12/Vulkan), Audio & Bink-Videos
- Validierung des Xenos-GPU-Backends (`d3d12` und `vulkan`), Behebung von Shader-Übersetzungs- oder Render-Target-Problemen (UE3-Post-Processing, EDRAM-Resolves, Tequila-Time-Effekte).
- Verifikation der Audioausgabe (`rexapu-sdl3`, XMA-Dekodierung) und der Bink-Videowiedergabe (`Movies/*.bik`).
- Ziel-Meilenstein: Stabiles Erreichen von Intro-Videos, Hauptmenü und Laden des ersten Levels (Hong Kong Marketplace).

### Phase 4: Gameplay-Stabilität, Input & PC-Qualitätsmerkmale
- Behebung von In-Game-Crashes, Physics-/Havok-/Massive-D-Zerstörungs-Problemen und Speicherlecks.
- Implementierung von `src/patches/timing_patches.cpp` (stabile Frametimes / 60+ FPS ohne beschleunigte Physik oder Tequila-Time-Fehler) und `src/patches/display_patches.cpp` (native Auflösungen, Seitenverhältnisse, FOV).
- Input-Anpassung (`src/hooks/input_hooks.cpp`) für moderne Controller (SDL3/XInput) und optional Maus/Tastatur.
- Konfigurations- & Savegame-Verwaltung (`src/config/`).

### Phase 5: Qualitätssicherung, Dokumentation & Clean-Room-Audit
- Vollständiger Spieldurchlauf-Test auf Abstürze, Grafikfehler und Speicherstabilität.
- Automatisierter Clean-Room-Audit (`git status`, `git ls-files`, Dateigrößen-/Endungsprüfung), um sicherzustellen, dass kein einziges geschütztes Asset oder generiertes Artefakt getrackt wird.
- Finale Nutzerdokumentation (`README.md`) mit Schritt-für-Schritt-Anleitung für Endnutzer (eigene ISO bereitstellen, lokal bauen, spielen).
