# v0.6.0 interaction and theme update

Scope: update the existing offline firmware; build and package only. No device write in this task.

- Book: use `请清楚的对我说出你的问题` after an insufficient spoken hold. Preserve voice/peak detection and short answers.
- Album: an available photo fills its original 240×320 canvas. Enter without chrome; the first physical button reveals Return and consumes the entire gesture. Return hides after 5 seconds without input. An empty album retains its upload QR and visible return.
- Edit card: show a connection dialog once per QR visit or reconnect. Return opens the avatar/name card; Cancel stays at the QR. Consume a held gesture when the dialog opens. Keep the mini-program protocol, photo commit and presentation acknowledgment unchanged.
- More: tutorial, controls, settings, themes, return. Remove device/about/license UI routes; retain legal notices in the distribution.
- Themes: Cyberpunk remains the default. Tech Green uses a dark forest background, mint focus and simple outline icons. Girl Pink uses a pale blush background, plum text and raspberry focus. Theme selection applies immediately and persists using save v5, migrating v1–v4 with the cyber default. Keep 20/24/32 px Chinese type, no new font prompt.
- Dodge: retain the safe opening and exact-frame collision acknowledgment. After the first pass, accelerate toward 260 px/s within about 30 seconds; narrow wave spacing to increase visible obstacles while never creating a three-lane wall. Remove the moving neon-outline treatment and vertical sprite bob; verify incremental rendering equals a fresh full redraw.

Assets: generated theme study at `assets/themes/theme-design-reference.png`; runtime uses native LVGL geometry and existing small sprites to keep the app below its 3 MiB partition and LVGL under 48 KiB. No new full-screen transform or double buffer.

Verification: state/gesture/dialog lifecycle tests; v4→v5 migration, theme save/corruption tests; seeded difficulty and display-stall regressions; all real 240×320 screens in all three themes; QR decode, packed font coverage, game incremental/full frame comparison; host/mini-program/tool suites; ESP-IDF build/size and independently verified release package. Physical panel response, sound, BLE phone interaction and button feel remain device acceptance items until this exact build is flashed.
