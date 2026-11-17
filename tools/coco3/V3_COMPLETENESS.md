# SCUMM v3 engine vs ScummVM (Loom, Indy 3 EGA) — 17 Nov 2026

Method: V3_OPCODES.md maps every instruction the three games use to ScummVM's
handler. This note adds what that count hides, checked against script_v5.cpp /
script_v3.cpp. Static only; nothing has run on a CoCo or an emulator.

## Found and fixed in this pass
- **print / printEgo used v2's text format.** v3 `print` is an actor, then
  sub-ops (at, colour, clipped, erase, centre, height, overhead, mumble) and a
  text string with `$FF` escapes. The old handler read the sub-op bytes as
  text, so every script using print would have gone out of step (1,183 uses
  in Loom, 488 + 632 printEgo in Indy 3). `print_v3` parses them, honours the
  colour, expands `$FF 4` (variable number) and `$FF 6` (actor name), and
  keeps 1/2/3 (newline, keep text, wait). Actors 252–254 print as plain text.

## Done (see V3_OPCODES.md for each handler)
- All 104 handlers the games use are mapped; verb save/restore, sentences,
  object header (walk-to in pixels), actor ops, cutscene/override, freeze depth.

## Gaps, by how much the games lean on them
| Gap | Uses | Effect today |
|---|---|---|
| print placement (at/centre/overhead/clipped/height) | every line | all text goes to the single dialog line |
| `$FF 5` verb name, `$FF 7` string in text | few | expands to nothing |
| stringOps / getStringWidth storage | Indy 80/18, Loom 16/1 | operands consumed; strings are empty, width 0 (save-game names, a few labels) |
| drawBox | Indy 117, Loom 16 | nothing drawn: Indy room 14 save screen, Loom distaff (room 70), area clears at (0,160)-(320,190) |
| oldRoomEffect | Indy 26, Loom 23 | transitions are hard cuts (fades 128/129/257) |
| saveLoadVars / save game | Indy 4–7 | not implemented (IQ points, save slots) |
| image verbs | none used | not needed |
| sentence freeze count | few | open |

## Not checked
Costume/animation edge cases, v3 walk-box path finding against ScummVM, charset
width tables, sound resource triggers, and anything needing the game running.
