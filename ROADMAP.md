# StrangleholdRecomp — Entwicklungs-Roadmap (`ROADMAP.md`)

Diese Roadmap dokumentiert die offenen technischen Aufgaben nach dem erfolgreichen Boot-Bring-up, dem Clean-Room-Asset-Management, dem Release-Build und dem F2-Einstellungsmenü.

---

## 1. Grafik & Shader-Übersetzung (Xenos → D3D12 / Vulkan)
- [ ] **Vollständiger Level-Sichtcheck (Hong Kong Marketplace bis Finale):** Systematische Prüfung aller UE3-Material-Shader, EDRAM-Resolves, Shadow-Maps und Post-Processing-Effekte (Tequila-Time-Blur, Bloom, Tiefenschärfe) unter D3D12 und Vulkan.
- [ ] **Backend-Vergleich & Auswahl im F2-Menü:** Umschalter für `d3d12` vs. `vulkan` sowie `resolution_scale_x/y` (interne Hochskalierung auf 1440p/4K) und Anisotropische Filterung direkt im F2-Overlay.
- [ ] **Seitenverhältnis & FOV:** Unterstützung für echte 16:9-/Ultrawide-Auflösungen (21:9) und konfigurierbares Sichtfeld (FOV) per Clean-Room-Patch in `src/patches/`.

## 2. Performance, Timing & 60-FPS-Stabilität
- [ ] **60-FPS-Gameplay- & Physik-Verifikation:** Prüfen, ob Havok-Physik (Massive-D-Zerstörung), Tequila-Time-Zeitlupe, Kamera-Interpolation und KI-Timing im 60-FPS-Modus (`src/hooks/timing_hooks.cpp`) exakt mit Originalgeschwindigkeit laufen oder zusätzliche DeltaTime-Clamps benötigen.
- [ ] **ReXGlue-SDK-Shims aktivieren:** Einbindung nativer Host-Shims (`XMemCpy`, `XMemSet`, `XMemSet128`, `memcpy`, `memmove`, `memset`, String-Funktionen aus `rexglue list shim`) in `config/stranglehold_analysis.toml`, um die CPU-Last im rekompilierten Code weiter zu senken.
- [ ] **UE3-Streaming-Performance:** Vergleich von Ladezeiten und Nachladerucklern zwischen `mount_mode = "disc_image"` (direkter ISO-Mount) und `mount_mode = "extract"` (entpackte `.xxx`-Pakete auf SSD).

## 3. Audio & Bink-Videos
- [ ] **XMA-Audio-Qualitätsprüfung:** Verifikation von Musik, Sprachausgabe (in allen 5 Sprachen `En`/`Fr`/`De`/`Es`/`It`) und SFX-Kanälen über `rexapu-sdl3` / FFmpeg-XMA-Dekodierung auf Knackser, Latenz oder abgeschnittene Dialoge.
- [ ] **Bink-Video-Wiedergabe (`Movies/*.bik`):** Prüfen von Bild-/Ton-Synchronisation und optionalem Intro-Skip-Toggle im F2-Menü.

## 4. Input & PC-Steuerung
- [ ] **Controller-Mapping & `gamecontrollerdb.txt`:** Saubere Unterstützung für Xbox-, DualSense- und Switch-Pro-Controller (inkl. Rumble/Vibration) über SDL3/XInput.
- [ ] **Native Maus- & Tastatur-Steuerung:** Optionaler Clean-Room-Input-Hook (`src/hooks/input_hooks.cpp`) für direktes Maus-Zielen (Raw Input → Kamera-/Fadenkreuz-Steuerung) und frei belegbare Tastatursteuerung.

## 5. XAM, Speicherstände & Profile
- [ ] **Savegames & Checkpoints (`XamContent*`):** End-to-End-Test von Spielstand-Erstellung, Autosave, Laden nach Neustart und Speicherung im `user_root`.
- [ ] **Offline-Verhalten & Xbox-Live-Aufrufe (`NetDll_*`):** Sicherstellen, dass Multiplayer-/Leaderboard-/Live-Menüs sauber ohne Hänger oder Dialog-Loops im Offline-Modus reagieren (ggf. gezielte Stubs in `src/stubs/xbox_stubs.cpp`).
- [ ] **Achievements & Profil-Einstellungen:** Prüfen von `XamUserReadProfileSettings` / `XamUserWriteProfileSettings` und Achievement-Benachrichtigungen (inkl. Ignorieren von Achievement ID `0`).

## 6. Qualitätssicherung, Plattformen & CI
- [ ] **Automatisierter Clean-Room-Pre-Commit-/CI-Check:** Integration eines kleinen Prüfskripts, das vor jedem Commit/PR sicherstellt, dass keine geschützten Dateiendungen, `generated/`, `local_game_data/`, `config.toml` oder hartcodierten Entwicklerpfade getrackt werden.
- [ ] **Multi-Region-Hashes:** Ergänzung bekannter SHA-256-Prüfsummen für PAL/EU- und JP-Retail-Versionen von `default.xex` in `src/assets/asset_manager.cpp`.
- [ ] **Linux- & macOS-Unterstützung:** Validierung des `linux-amd64`-Presets (Clang + Vulkan + `lld`) sowie portable Fallback-Implementierung des Setup-Wizards für Nicht-Windows-Systeme.
