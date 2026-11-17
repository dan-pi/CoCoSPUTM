# SCUMM v2 engine vs ScummVM (script_v2.cpp, input.cpp, verbs.cpp) — 17 Nov 2026

Method: read ScummVM's v2 opcode table, sub-op handlers and keyboard code
side by side with src/script.c, src/vm.c and src/script_ops_v2.h.
Static comparison only; nothing run on hardware or an emulator.

## Matches
- Opcode table: all 128 slots mapped. Only 0x5c/0x6b/0x6e are no-ops, as in ScummVM (o2_dummy).
- Sub-ops: actorOps, roomOps (scroll clamps to 20..width-20 chars, room colour), resourceRoutines,
  cursorCommand, lights (flashlight in MM), verbOps, doSentence (reset 0xFB / stop 0xFC).
- Cutscene start/end/override state, camera min/max and setCameraAt.
- Keyboard: override key, pause (space), restart (F8), message speed; unhandled keys go to the
  input-event script via VAR_CURRENT_KEY.
- Room palette, flashlight, save/load, sentence line and inventory UI exist.

## Known differences (by design or hardware)
- Platform-specific skip keys (C64 RETURN/F7, NES Shift-B, MM F4): we use the single override key.
- F-keys are not converted to 1..9 for VAR_KEYPRESS; the CoCo keymap supplies its own codes.
- C64 SID and CoCo/OPL sound replace the original sound engines.
- Screen is 160x200 (MM/Zak composited to CoCo palettes), not the original 320x200 EGA/C64 modes.

## Not checked yet
- Walk-box and path-finding edge cases, costume animation limits, talk/message timing,
  per-frame variable update order, MM v0-specific F5 script.
