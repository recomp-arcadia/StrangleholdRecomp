# StrangleholdRecomp — Initiale ReXGlue-Analyse (`ANALYSIS_LOG.md`)

> **Datum:** 2026-12-02  
> **Toolkit:** ReXGlue v0.12.0 (`D:\Rexglue\bin\rexglue.exe`)  
> **Manifest:** [stranglehold_manifest.toml](file:///e:/git/StrangleholdRecomp/stranglehold_manifest.toml) + [config/stranglehold_analysis.toml](file:///e:/git/StrangleholdRecomp/config/stranglehold_analysis.toml)  
> **Eingabe (lokal, nicht in Git):** `local_game_data/default.xex` (extrahiert aus `D:\Stranglehold\John Woo Presents Stranglehold (USA) (En,Fr,De,Es,It).iso`)  
> **Ausgabe (lokal, nicht in Git):** `generated/default/`

---

## 1. XEX-Metadaten & Image-Layout

| Eigenschaft | Wert |
|---|---|
| **Title ID** | `4D5707D2` (Midway / Tiger Hill — *John Woo Presents Stranglehold*) |
| **Media ID** | `00A5CD57` |
| **Version** | `0.0.0.3` |
| **Build-Zeitstempel (Filetime)** | `2007-08-17 10:49:53 UTC` |
| **Image-Basis / Größe** | `0x82000000` / `0x1470000` (~20,44 MiB virtuell) |
| **Import-Thunk-Tabelle** | `0x83277F34` – `0x83278E34` (Ende von `.text`) |

### PE/XEX-Sektionen (11 geladen, 1 übersprungen)

| Sektion | Adresse | Größe | Ausführbar | Bemerkung |
|---|---:|---:|:---:|---|
| `.rdata` | `0x82000400` | `0x341B60` | Nein | Read-only-Daten, RTTI/Vtables, Strings |
| `.pdata` | `0x82342000` | `0x0A64D0` | Nein | Xbox-360 Exception-/Unwind-Tabelle (~85.140 Einträge) |
| `BINKBSS` | `0x823E8600` | `0x0028C8` | Nein | Statisch gelinkter Bink-Video-Decoder (BSS) |
| `.text` | `0x823F0000` | `0xE88E34` | **Ja** | Hauptcode (~14,53 MiB PPC-Code) |
| `BINK` | `0x83279000` | `0x011AB4` | **Ja** | Statisch gelinkter Bink-Video-Decoder (Code, ~70,7 KiB) |
| `.data` | `0x83290000` | `0x155FAC` | Nein | Initialisierte globale Daten |
| `.XBMOVIE` | `0x833E6000` | `0x00000C` | Nein | Xbox-Movie-Metadaten |
| `.tls` | `0x833E6200` | `0x000011` | Nein | Thread-Local Storage |
| `BINKDATA` | `0x833E6400` | `0x003D80` | Nein | Bink-Video-Daten |
| `.idata` | `0x833F0000` | `0x00045E` | Nein | Import-Directory |
| `.XBLD` | `0x83400000` | `0x0000B0` | Nein | Build-Info |
| `.reloc` | *(übersprungen)* | — | — | Hinweis im Log: `skipping section '.reloc' (extends past image end 0x83470000)` — unkritisch für statische Rekompilierung |

---

## 2. Analyse- & Codegen-Ergebnisse

Alle 6 Analysephasen (`Register` → `Scan` → `Discover` → `GapFill` → `Merge` → `Validate`) sowie `Write` liefen **fehlerfrei mit Exit-Code 0** durch (~38,7 s beim initialen Schreiben, ~25,9 s bei vollständigem Re-Analyze).

| Kennzahl | Ergebnis |
|---|---|
| **Erfolgreich analysierte & versiegelte Funktionen** | **104.222** (`FunctionGraph::SealAllReady: sealed 104222 functions, 0 could not seal`) |
| — davon anonyme Funktionen (`sub_*`) | `103.985` |
| — davon benannte Entry/Save-Restore-Helfer (`xstart`, `__savegprlr_*`, `__restgprlr_*`, `__savefpr_*`, …) | `237` |
| **Funktions-Importe (`__imp__*`)** | `240` (zzgl. `10` Variablen-Importe = `250` Import-Symbole gesamt) |
| **Gesamtzahl `DECLARE_REX_FUNC` in `stranglehold_funcs.h`** | `104.462` |
| **Erkannte RTTI Complete Object Locators (`VTableScanner`)** | `399` (u. a. zahlreiche Havok-Physik-Klassen `hk*`) |
| **Aufgelöste Switch-/Jump-Tables (`switch (...)` im generierten C++)** | `979` |
| **Funktionen mit geteilten Registern in SEH-Funclets** | `38.710` |
| **MMIO-Zugriffe (`codegen.mmio.json`)** | `39` matched, `6` guarded, `0` unserved, `0` unsupported |
| **Generierte Dateien in `generated/default/`** | `484` Dateien (`239` `.cpp`, `240` `.h`, `5` Metadaten/CMake-Dateien), Gesamtgröße **255,87 MiB** (`max_file_bytes = 1 MiB`) |

---

## 3. Warnungen & Diagnostik aus dem Analyse-Log

Aus dem vollständigen `--log-level=debug`-Lauf (`125.991` Log-Zeilen) ergaben sich **0 Codegen-Fehler** und **0 Codegen-Warnungen** (keine unversiegelten Funktionen, keine unaufgelösten indirekten Sprünge, keine fehlenden Switch-Tables, keine Überlappungs-/Validierungskonflikte).

### 3.1 Aufgetretene System-/Core-Meldungen (unkritisch)
1. **`[W/E core] log file C:/Users/djwes/AppData/Roaming/rexglue/logs\rexglue_001.log could not be opened`**
   - Ursache: ReXGlue versucht standardmäßig, ein globales Log unter `%APPDATA%\rexglue\logs\` zu öffnen (in eingeschränkten Umgebungen ggf. blockiert). Mit `--log-file <pfad>` umgehbar; kein Einfluss auf Analyse oder Codegen.
2. **`[W system] Achievement manager: refusing achievement with ID 0`**
   - Ursache: XDBF-Titelmetadaten in `default.xex` enthalten einen Platzhalter-/Ungültigkeits-Eintrag mit Achievement-ID `0`, den ReXGlue sauber ignoriert.
3. **`[D codegen] BinaryView: skipping section '.reloc' (extends past image end 0x83470000)`**
   - Ursache: Standardverhalten bei Xbox-360-XEX-Images mit fester Ladeadresse (`0x82000000`); Relocations werden für statische Rekompilierung nicht benötigt.

### 3.2 Guarded MMIO-Zugriffe (`codegen.mmio.json`)
ReXGlue hat 6 MMIO-Zugriffe als `guarded` markiert (`0` unserved, `0` unsupported):
- `0x82401FA0` in `sub_82401F20` (`write`, Grund: `eieio`)
- `0x82407740` in `sub_82407738` (`read`, Grund: `offset`)
- `0x82407750` in `sub_82407748` (`write`, Grund: `offset`)
- `0x82EB15C0` in `sub_82EB1528` (`write`, Grund: `offset`)
- `0x82EB1648` in `sub_82EB15F8` (`write`, Grund: `offset`)
- `0x82EB19A8` in `sub_82EB1890` (`write`, Grund: `offset`)

Diese 6 Stellen sind von ReXGlue bereits mit dynamischem MMIO-Guard abgesichert und stellen **keinen** Compile-Blocker dar, sollten aber bei späteren GPU-/Ringbuffer-Bring-up-Tests im Blick behalten werden.

---

## 4. Analyse der Kernel- & XAM-Importe (240 Funktionen + 10 Variablen)

Alle **240 von 240** Funktions-Importen aus `xboxkrnl.exe` (`161` Symbole inkl. `10` Variablen) und `xam.xex` (`89` Symbole) wurden gegen die Binaries in `D:\Rexglue` (`rexkernel`, `rexxam`, `rexgpu`, `rexapu`, `rexhid`) abgeglichen:
- **Fehlende Symbole beim Linken:** **`0`** (alle 240 `__imp__*`-Symbole sind im ReXGlue v0.12.0 SDK vorhanden).
- **Variablen-Importe (10, alle gepatcht):** `VdHSIOCalibrationLock`, `KeTimeStampBundle`, `VdGpuClockInMHz`, `KeCertMonitorData`, `VdGlobalDevice`, `XexExecutableModuleHandle`, `KeDebugMonitorData`, `ExThreadObjectType`, `ExLoadedCommandLine`, `XboxKrnlVersion`.

### Verteilung der 240 Funktions-Importe
- **Xbox Kernel (`xboxkrnl`, 107):** Speicherverwaltung (`NtAllocateVirtualMemory`, `MmAllocatePhysicalMemoryEx`, …), Dateisystem (`NtCreateFile`, `NtReadFile`, `NtReadFileScatter`, …), Threading/Sync (`ExCreateThread`, `KeWaitFor*`, `Rtl*CriticalSection`, `KeTls*`), Exception-Handling (`RtlRaiseException`, `RtlUnwind`, `RtlCaptureContext`), XEX-Loader (`XexGetModuleHandle`, `XexGetProcedureAddress`).
- **XAM / Profil / UI / Voice (49):** Input (`XamInputGetState`, `XamInputSetState`, `XamInputGetCapabilities`), Content/Saves (`XamContentCreateEx`, `XamContentCreateEnumerator`), Profil/Live (`XamUserReadProfileSettings`, `XamUserWriteProfileSettings`, `XamSessionCreateHandle`), UI-Dialoge (`XamShowSigninUI`, `XamShowMessageBoxUIEx`, `XamShowDeviceSelectorUI`), Voice (`XamVoice*`).
- **Networking (`NetDll_*`, 40):** Vollständiger Xbox-Live/Winsock-Stack (`NetDll_WSA*`, `NetDll_XNet*`, `NetDll_socket`/`bind`/`connect`/`recv`/`send`/`select`). *(Hinweis: Für Singleplayer-Bring-up unkritisch, ggf. später Stubs/Offline-Verhalten prüfen.)*
- **Audio / XMA (21):** `XAudio*` (5) + Hardware-XMA-Dekodierung `XMA*` (16).
- **Video / Xenos GPU (`Vd*`, 20):** Ringbuffer, Command Buffer, EDRAM-Retraining, `VdSwap`, Display-Modi & Interrupt-Callbacks.
- **CRT / SEH (3):** `__C_specific_handler`, `_vsnprintf`, `sprintf`.

---

## 5. UE3- & Stranglehold-spezifische Besonderheiten

1. **Massives SEH-/Exception-Aufkommen (`38.710` Funktionen mit SEH-Funclets):**
   - Typisch für frühe Xbox-360-UE3-Titel (2007) mit MSVC-XDK-Kompilierung.
   - Erfordert zwingend `clang++` mit `-fasync-exceptions` (wird von `rexglue_recomp_options.cmake` automatisch gesetzt). Ein Build mit normalem MSVC `cl.exe` oder ohne asynchrone Exceptions ist nicht zulässig.
2. **Havok-Physik-Engine (Massive-D-Zerstörung):**
   - `VTableScanner` identifizierte zahlreiche Havok-Klassen (`hkCharacterProxy`, `hkCollisionFilter`, `hkMoppEmbeddedShape`, `hkConvexListShape`, `hkStorageExtendedMeshShape`, …).
   - Bei späterem 60+-FPS-Patching muss die Physik-/Tequila-Time-Zeitschritt-Kopplung genau geprüft werden.
3. **Statisch gelinkter Bink-Video-Decoder (`BINK` / `BINKDATA` / `BINKBSS`):**
   - Der Bink-Decoder liegt direkt als PPC-Code in der eigenen ausführbaren Sektion `BINK` (`0x83279000`, `0x11AB4` Bytes) und wird vollständig mit rekompiliert.
   - 49 `.bik`-Videos (`2,62 GiB`) liegen unter `StrangleholdGame/Movies/`.
4. **Hohe Code-Menge (`255,87 MiB` generiertes C++ in `239` TUs):**
   - Für den ersten Compile-Durchlauf empfiehlt sich `Debug` (ReXGlue nutzt dafür automatisch `-O1 -gline-tables-only` + Precompiled Header `stranglehold_pch.h`) mit Ninja-Parallelisierung und ausreichend RAM.
5. **Runtime-Asset-Bereitstellung:**
   - Für `codegen` genügt `local_game_data/default.xex`.
   - Für den späteren **Start** von `stranglehold.exe` muss entweder das vollständige ISO (`D:\Stranglehold\*.iso`) via `kDiscImage` gemountet oder einmalig per `python tools/extract_game_data.py --iso "D:\Stranglehold" --full` nach `local_game_data/` extrahiert werden.

---

## 6. Blocker-Bewertung vor dem ersten Compile-Durchlauf

| Bereich | Status | Bewertung |
|---|---|---|
| **Statische Analyse / Unversiegelte Funktionen** | **Kein Blocker** | `104.222 / 104.222` Funktionen versiegelt (`0` Fehler, `0` fehlende Switch-Tables). |
| **Fehlende Kernel-/XAM-Importe** | **Kein Blocker** | `240 / 240` `__imp__*`-Symbole im ReXGlue v0.12.0 SDK vorhanden. |
| **Build-Umgebung (`PATH` / Developer Shell)** | **Konfigurations-Voraussetzung** | `cmake.exe` (VS Build Tools), `ninja.exe` (VS Build Tools) und `clang++` (`C:\Program Files\LLVM\bin`) sind installiert, aber nicht im Standard-`PATH`. Der erste Compile-Durchlauf muss in einer `vcvars64`-Umgebung mit `LLVM\bin` + VS-CMake/Ninja im `PATH` gestartet werden. |
| **Clang-Version (`23.1.6` vs. SDK `22.1.8`)** | **Zu verifizieren** | Das SDK wurde mit Clang `22.1.8` gebaut, lokal ist Clang `23.1.6` installiert. Unter Windows (MSVC-ABI) voraussichtlich kompatibel, muss aber beim ersten Configure/Compile/Link verifiziert werden. |
| **Build-Zeit & RAM-Bedarf** | **Zu beachten** | `239` generierte `.cpp`-Dateien (`255,87 MiB`) mit `clang++` + PCH benötigen je nach CPU/RAM einige Minuten und ggf. Begrenzung der parallelen Ninja-Jobs (`-j`), falls der Arbeitsspeicher knapp wird. |
