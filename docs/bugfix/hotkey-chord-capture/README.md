# Hotkey chord capture

**Status:** done  
**Ship path:** hotfix  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\hotkey_chord_capture_8ca3992f.plan.md`

## Problem

In-game Game Settings / Options Hotkeys fails to capture multi-key bindings such as Ctrl+R or Shift+R.

## Root cause

`OptionsHotkeysKey` already builds chords from modifier state. Keys often never reach it: after selecting a command, keyboard focus is the command listbox, whose type-ahead consumes letter keys (including with Ctrl/Shift).

## Fix (locked)

1. Capture-first intercept in `WindowXlat` before `winProcessKey` when `OptionsHotkeysIsCapturing()`.
2. Listbox type-ahead returns `MSG_IGNORED` when modifiers held or capturing.
3. Keep `startCapture` parent focus; update waiting note for chords.

## Out of scope

GameLauncher Hotkeys tab; conflict dialog; button bare-letter capture.

## Acceptance

Change on a command → Ctrl+R / Shift+R apply as `Ctrl + R` / `Shift + R` and write `Modifiers = CTRL` / `SHIFT` in Hotkeys.ini.
