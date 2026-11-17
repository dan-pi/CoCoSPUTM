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

## v2 audit against ScummVM (input/variables pass)

Checked against `ScummEngine_v2::setupScummVars`, `checkExecVerbs`,
`runInputScript`, `processKeyboard` and the sound-engine music timer.

* Variable numbering matches ScummVM's v2 table (VAR_MUSIC_TIMER 17,
  KEYPRESS 39, CUTSCENEEXIT_KEY 40, TALK_ACTOR 41 ...).
* VAR_MUSIC_TIMER: ScummVM only updates it from the sound engine. The engine
  writes it on startSound and advances it per tick (vm.c); the C64/SID path
  deliberately does not write it (Amiga scripts do not wait on it there).
  I could not decode the raw v2 scripts to prove no Zak/MM script reads
  var 17, so this is **not verified from the game data**.
* Design difference (kept): v2 here routes input through script 4 with
  VAR_INPUT_EVENT instead of ScummVM's checkExecVerbs/click-area variables.
  Behaviour was checked by tests/coco3/test_v2_sentences.py, not by running.
* SCENE_CURSOR_Y is not clamped to -1 outside the scene; the only caller path
  already range-checks y (16..143) before starting the script, so left as is.
* VAR_CURRENT_KEY is only written for keys that are not verb/inventory
  shortcuts; ScummVM writes VAR_KEYPRESS for every key. Not changed (free
  bytes, no known script depends on it). Open.
* Loom (v3) right button: ScummVM treats it as a normal click in Loom; input.c
  maps it to the override key for all games. Open, minor.
* Not audited: walk-box edge cases, costume animation limits, talk timing,
  MM v0 F5 script.

No v2 code changed in this pass; nothing has been run on hardware.
