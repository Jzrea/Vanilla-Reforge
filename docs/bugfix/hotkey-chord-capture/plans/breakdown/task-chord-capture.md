# Task: in-game hotkey chord capture

**Status:** done  
**Depends:** none  
**Locked plan:** `C:\Users\ZeroTwo\.cursor\plans\hotkey_chord_capture_8ca3992f.plan.md`

## Role / objective

Builder: make Ctrl/Shift/Alt + key chords reach `OptionsHotkeysKey` during Options Hotkeys capture.

## MUST MATCH (locked)

1. Add `Bool OptionsHotkeysIsCapturing( void );` (true when `s_capture != CAPTURE_NONE`).
2. In `WindowTranslator` for `MSG_RAW_KEY_DOWN` / `UP`, **before** `winProcessKey`: if capturing, call `OptionsHotkeysKey( key, fullState )` with the message’s full integer state; on TRUE set `WIN_INPUT_USED` and skip the listbox/gadget path.
3. Declare next to existing Options hotkeys decls (`OptionsMenu.cpp` forward decls and/or `GUICallbacks.h`).
4. In `GadgetListBox` `GWM_CHAR` type-ahead `default`: if Ctrl/Alt/Shift set **or** `OptionsHotkeysIsCapturing()`, `return MSG_IGNORED`.
5. Keep `startCapture` → `winSetFocus(s_parent)`.
6. Waiting note: mention Ctrl/Alt/Shift chords.

## MUST NOT

- Do not change GameLauncher / ModManager.
- Do not change conflict dialog, button bare-letter capture, or add new meta commands.
- Do not commit/push.

## Owned files

- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/OptionsMenuHotkeys.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/OptionsMenu.cpp` (decls only if needed)
- `GeneralsMD/Code/GameEngine/Include/GameClient/GUICallbacks.h` (if decls live there)
- `GeneralsMD/Code/GameEngine/Source/GameClient/MessageStream/WindowXlat.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/Gadget/GadgetListBox.cpp`

## Ordered steps

1. Implement `OptionsHotkeysIsCapturing` + declare for WindowXlat/ListBox.
2. Intercept RAW_KEY in WindowXlat with full Int state before winProcessKey.
3. Listbox type-ahead MSG_IGNORED when modifiers or capturing.
4. Update capture waiting note text for chords.
5. Confirm startCapture still focuses parent.

## Proof

Source greps: `OptionsHotkeysIsCapturing`, WindowXlat call before `winProcessKey`, listbox ignore branch, waiting-note string. Handoff with LOCK/PROOF pairs. No full test_gameengine suite.
