# StrangleholdRecomp

[English](README.md) | [Deutsch](README_de.md)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Eine **Clean-Room-konforme native PC-Rekompilierung** der Xbox-360-Version von *John Woo Presents Stranglehold* (Unreal Engine 3, Title ID `4D5707D2`) auf Basis des **ReXGlue SDK v0.12.0** (PowerPC → natives C++23).

---

## Rechtlicher Hinweis (Clean-Room & Bring Your Own Game)

> **WICHTIG:** Dieses Repository enthält **keinerlei urheberrechtlich geschützte Spieldateien, Original-Binaries (`default.xex`), Assets (`.iso`, `.xxx`, `.bik`, `.xma`, `Coalesced.ini`, Sprachpakete) oder daraus rekompilierten C++-Code (`generated/`).**

- Sämtlicher Code in diesem Repository ist eigenständig entwickelter Clean-Room-Host-, Konfigurations-, Validierungs-, UI- und Hook-Code.
- Um *StrangleholdRecomp* zu bauen und zu spielen, **musst du deine eigene, legal erworbene Xbox-360-Kopie von *Stranglehold*** (als `.iso` oder lokal extrahierten Ordner) bereitstellen.
- Die statische Rekompilierung (`rexglue codegen`) sowie das Einbinden der Spieldateien finden ausschließlich lokal auf deinem Rechner statt.

---

## Aktuelle Features

- **Natives x64-PC-Executable** (D3D12 / Vulkan Xenos-GPU-Backend, SDL3 Audio/UI/Input, persistenter Shader-/Pipeline-Cache).
- **Clean-Room Asset-Management (BYOG):**
  - Automatischer Windows-Setup-Wizard beim ersten Start oder manuelle Konfiguration über `config.toml`.
  - Unterstützt **direktes ISO-Mounting** (`mount_mode = "disc_image"` via ReXGlue GDFX-Provider — kein 6,7-GiB-Duplikat nötig) sowie **vollständige lokale Extraktion** (`mount_mode = "extract"`).
  - Strukturelle Validierung + **SHA-256-Prüfsummenabgleich** für `default.xex`.
- **Portable Windows-App & RecompLauncher-Integration (`StrangleholdRecomp.exe`):**
  - Clean-Room-Wrapper ohne Spieldateien (kein Repository-Clone und kein Python nötig).
  - Unterstützt **RecompLauncher Easy Setup** (`recomplauncher.json` mit automatischem `--prepare` / `--play`, Einstellungen für Auflösung, 60 FPS und Sprache sowie Save-/Log-Verwaltung) sowie den eigenständigen GUI-Builder.
  - Installiert fehlende Windows-C++-Build-Tools (**Visual Studio Build Tools**, **LLVM/Clang**, **CMake**, **Ninja**) sowie das **ReXGlue SDK v0.12.0** bei Bedarf automatisch, validiert deine ISO, rekompiliert `stranglehold.exe` lokal und richtet `config.toml` ein.
- **In-Game-Einstellungsmenü (`F2`):**
  - Live-FPS- & Frametime-Anzeige.
  - **Framerate-Umschaltung:** `Original (30 FPS)` ↔ `60 FPS` (inkl. gezieltem UE3-`FEngineLoop::Tick`-Timing-Hook).
  - **Auflösungs-Multiplikator:** `1x (720p)`, `2x (1440p)`, `3x (4K)`, `4x (5K)` mit direktem Neustart-Button.
  - **Sprachauswahl:** `English (En)`, `Français (Fr)`, `Deutsch (De)`, `Español (Es)`, `Italiano (It)` mit direktem Neustart-Button.

---

## Schnellstart für Endnutzer: RecompLauncher oder Portable Release (`StrangleholdRecomp.exe`)

Die einfachste Methode, um *StrangleholdRecomp* lokal aus deiner eigenen ISO zu bauen und zu spielen, ist über **[RecompLauncher](https://recomplauncher.com)** oder das portable ZIP-Release (`StrangleholdRecomp-*-Windows-x64.zip` unter **GitHub Releases**):

### Was wird benötigt?
1. **RecompLauncher** (empfohlen) **oder** das entpackte **`StrangleholdRecomp-*-Windows-x64.zip`** (enthält `StrangleholdRecomp.exe` + `recomplauncher.json` — keinerlei Spieldateien).
2. **Deine eigene Xbox-360-ISO** (oder ein lokal extrahierter Ordner) von *Stranglehold*.
3. **Windows-C++-Build-Tools & ReXGlue SDK (automatisch):**
   - Falls **Visual Studio Build Tools (C++-Workload)**, **LLVM/Clang**, **CMake**, **Ninja** oder das **ReXGlue SDK v0.12.0** fehlen, installiert bzw. lädt `StrangleholdRecomp.exe` diese beim Setup automatisch nach (für VS Build Tools / LLVM erscheint ggf. einmalig eine Windows-UAC-Abfrage; Python oder ein Git-Clone sind nicht erforderlich).

### Ablauf mit RecompLauncher (empfohlen)
1. Installiere *StrangleholdRecomp* in **RecompLauncher** (oder füge den entpackten Release-Ordner über *Developer Tools → Add a build* hinzu).
2. Wähle im Easy Setup deine Xbox-360-`.iso`-Datei (oder deinen extrahierten Spielordner) aus.
3. RecompLauncher startet automatisch `StrangleholdRecomp.exe --prepare`, lädt bei Bedarf das ReXGlue SDK herunter, rekompiliert `stranglehold.exe` lokal in den `recompdata`-Ordner und erlaubt anschließend direkt **Play** sowie die Konfiguration von Auflösung, Framerate und Sprache im Launcher.

### Ablauf ohne Launcher (Standalone GUI)
1. Entpacke `StrangleholdRecomp-*-Windows-x64.zip` und starte **`StrangleholdRecomp.exe`**.
2. Wähle unter **1. Stranglehold ISO / Folder** deine Xbox-360-`.iso`-Datei (oder deinen extrahierten Spielordner) aus.
3. Lasse **2. ReXGlue SDK** leer, damit das SDK automatisch heruntergeladen wird (oder gib einen bereits vorhandenen lokalen SDK-Pfad an).
4. Wähle optional **Installationsverzeichnis**, **ISO-Modus** (*Direct ISO* empfohlen), **Startsprache**, **Auflösung** (`720p`–`5K`) und ob eine **Desktop-Verknüpfung** erstellt werden soll.
5. Klicke auf **Install & Build**. Der Builder validiert deine ISO (SHA-256), extrahiert `default.xex` lokal für `rexglue codegen`, kompiliert die Release-Version von `stranglehold.exe` (ca. 3–5 Minuten) und installiert alles spielfertig inklusive `config.toml` und Laufzeit-DLLs.
6. Danach kannst du das Spiel direkt über **Launch Game** oder die Desktop-Verknüpfung starten.

---

## Manueller Build aus dem Repository (Entwickler)

1. **ReXGlue SDK `v0.12.0`** (z. B. installiert unter `C:\Rexglue` oder `D:\Rexglue`).
2. **LLVM / Clang** (`clang++` mit MSVC-Target `x86_64-pc-windows-msvc`, empfohlen Clang 22+).
3. **Visual Studio Build Tools** (MSVC-CRT/STL, Windows 10/11 SDK, CMake ≥ 3.25, Ninja).
4. **Python 3.10+** (für die lokalen Hilfsskripte).
5. **Deine eigene Xbox-360-ISO** (oder extrahierte Dateien) von *Stranglehold*.

---

## Schritt-für-Schritt-Build-Anleitung

### 1. Umgebungsvariable für das ReXGlue SDK setzen
Setze `REXGLUE_SDK` auf dein lokales ReXGlue-Installationsverzeichnis (PowerShell):

```powershell
$env:REXGLUE_SDK = "C:\Pfad\zu\Rexglue"
```

### 2. `default.xex` lokal für `rexglue codegen` extrahieren
Extrahiere `default.xex` aus deiner eigenen ISO in das von Git ignorierte Verzeichnis `local_game_data/`:

```powershell
python tools/extract_game_data.py --iso "C:\Pfad\zu\Stranglehold.iso" --out local_game_data --xex-only
```

*(Alternativ kannst du mit `--full` alle Spieldateien lokal nach `local_game_data/` entpacken.)*

### 3. Konfigurieren & Bauen (Release empfohlen)
Das Clean-Room-Build-Skript bindet automatisch `vcvars64`, CMake, Ninja und Clang ein und startet `rexglue codegen` (Ausgabe nach `generated/default/`, von Git ignoriert) sowie den C++-Build:

```powershell
# Einmalig CMake konfigurieren:
python tools/build.py --configure-only

# Optimierten Release-Build erstellen (empfohlen für volle Performance):
python tools/build.py --build-only --config Release -j 6
```

*(Alternativ direkt mit CMake in einer VS-Developer-Shell + Clang im `PATH`: `cmake --preset win-amd64 -DREXGLUE_SDK_DIR=<Pfad>` und `cmake --build --preset win-amd64-release`.)*

Das fertige Programm liegt anschließend unter:
`out/build/win-amd64/Release/stranglehold.exe`

### 4. Selbsttest ausführen (optional)
Prüft das BYOG-Asset-Management auf saubere Fehlerbehandlung bei fehlenden/defekten Dateien (und validiert optional deine lokale ISO, wenn `STRANGLEHOLD_GAME_PATH` gesetzt ist):

```powershell
$env:STRANGLEHOLD_GAME_PATH = "C:\Pfad\zu\Stranglehold.iso"
.\out\build\win-amd64\Release\stranglehold_asset_selftest.exe
```

---

## Anleitung für Endnutzer (Eigene Spieldateien einbinden)

### Option A: Geführter Setup-Wizard (empfohlen)
1. Starte `stranglehold.exe`.
2. Wenn noch keine `config.toml` existiert, öffnet sich automatisch der Setup-Dialog:
   - Wähle entweder deine **Xbox-360-`.iso`-Datei** oder einen **bereits extrahierten Stranglehold-Ordner**.
   - Bei einer ISO wähle zwischen **direktem ISO-Mount** (`disc_image`, schnell & platzsparend) oder **vollständiger Extraktion** (`extract`).
3. Das Programm validiert deine Dateien und speichert die Einstellungen in `config.toml` neben `stranglehold.exe`.

### Option B: Manuelle `config.toml`
Kopiere [config.toml.example](config.toml.example) als `config.toml` neben `stranglehold.exe` und passe `source_path` an:

```toml
[assets]
source_path = "C:/Pfad/zu/deiner/Stranglehold.iso"
data_dir = "./local_game_data"
mount_mode = "disc_image"  # "disc_image" oder "extract"

[gameplay]
fps_mode = "original"      # "original" (30 FPS) oder "60" (60 FPS)
language = "de"            # "en", "fr", "de", "es", "it"
resolution_scale = 1       # 1 = 720p, 2 = 1440p, 3 = 4K, 4 = 5K
```

### Nützliche Startparameter & Hotkeys
- **`F2` (im Spiel):** Öffnet/schließt das Einstellungsmenü (FPS `Original` / `60 FPS` live umschalten, Auflösungs-Multiplikator `720p`–`5K` und Sprache `En`/`Fr`/`De`/`Es`/`It` wählen).
- `--game-path "<Pfad>"`: Überschreibt `source_path` für den aktuellen Start.
- `--config "<Pfad>"`: Nutzt eine alternative `config.toml`.
- `--check-assets`: Validiert die konfigurierten Spieldateien ohne Spielstart.
- `--no-wizard`: Deaktiviert den GUI-Setup-Dialog (bricht bei fehlenden Dateien mit Anleitung ab).

---

## Weiterführende Dokumentation
- [ARCHITECTURE.md](ARCHITECTURE.md) — Clean-Room-Architektur, Verzeichnisstruktur & Phasenplan
- [ANALYSIS_LOG.md](ANALYSIS_LOG.md) — Ergebnisse der statischen ReXGlue-Analyse (`104.222` Funktionen, `240` Importe)
- [ROADMAP.md](ROADMAP.md) — Offene Punkte & geplante Verbesserungen
