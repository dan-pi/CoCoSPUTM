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
| print placement (at/centre/clipped/height) | every line | **done** (`script_v3_text.c`): speech and print(254) text are drawn on the 40x25 text grid at the slot's position, wrapped at its right edge, centred when asked; overhead (unused) is not drawn |
| `$FF 5` verb name in text | few | expands to nothing |
| stringOps / getStringWidth storage | Indy 80/18, Loom 16/1 | **done** (`script_v3_str.c`, low code window): 4 strings of 15 characters; width is 8 pixels a character; `$FF 7` in print text shows a string |
| drawBox | Indy 117, Loom 16 | **done** (`script_v3_text.c`): up to 6 filled boxes are kept and redrawn over the picture each frame, dropped on a room change; corners are taken as given (no swap or clip), x rounded to a pixel pair |
| oldRoomEffect | Indy 26, Loom 23 | **approximated**: any non-zero effect makes the next room change a wipe in from the left (20 steps of 16 pixels; the old picture is blanked); no effect is a cut. Not looked at on a screen |
| saveLoadVars / save game | Indy 4–7 | not implemented (IQ points, save slots) |
| image verbs | none used | not needed |
| sentence freeze count | few | open |

## Not checked
Costume/animation edge cases, v3 walk-box path finding against ScummVM, charset
width tables, sound resource triggers, and anything needing the game running.

## Why the remaining gaps are not done yet: code-bank capacity (17 Nov 2026)
Free bytes per bank in the Loom engine (Indy 3 is within a few bytes of the same):

| region | free |
|---|---:|
| bank 0 (vm) | 138 |
| bank 1 (script + v3 data) | 71 |
| bank 2 (actor, resource, disk) | 139 |
| bank 3 (graphics) | 140 |
| bank 4 (sound, start-up) | 63 |
| bank 6 (v3 navigation) | 32 |
| fixed code / fixed data | 19 / 20 |
| low code/data | 465 |

The first attempt at print placement overflowed the banks. After the opcode
table moved into assembly (bank 1 gained about 1,070 bytes) a lean version
fits: `script_v3_text.c` in bank 1 plus thin hooks in gfx and vm. Bank 1 free
bytes now: Loom 115, Indy 3 52; low window 53 (zak 1,252, mm 1,196); fixed code has 7. drawBox
needed trimming to fit: no clipping, swapping or merging of boxes. Facts it turned up:

- ScummVM places v3 speech from sticky per-slot state (x, y, right edge,
  colour, centre), so every `print` that has a `Pos` or `Center` (Loom: 429
  with Pos, 1,045 with Center; Indy 3: 195 and 80) wants a place on the
  picture. Today all speech goes to the two dialog rows at the top.
- Speech colour is the actor's talk colour; the print colour only applies to
  actor 255 (and text slots 254, 253, 252).
- ScummVM's v3 default for a text slot is position 0,0 (not v2's 2,5).
- Code space has to come first. Options: a seventh code bank (blocks are all
  assigned: it would come out of the resource heap, the sound area or the
  actor canvases), dropping the 256-byte opcode table for the switch directly
  (+256 in bank 1 only), or removing v2-only code from the v3 builds.

Strings: the table (4 x 16 bytes) and its code live in the low window, so bank
1 pays only for the calls. To make room the v3 builds' malloc arena is 1,408
bytes (was 1,536). A string past 4 live ones takes over the last slot; a
longer one is cut at 15 characters. Escapes inside a loaded string are not
kept. The save-game text entry (Indy room 14) is the user of these and has not
been tried.

oldRoomEffect: ScummVM's o4_oldRoomEffect stores the effect for the next room
switch (a != 0) or runs fadeIn(_newEffect) (a == 0); 128/129 are dissolves,
1-6 wipes. Here every non-zero effect is one wipe (`fade` in gfx_coco.c, v3
full-height path only; v2 keeps its iris), set by `gfx_overlay_dirty(8, on)`
and cleared when it has run. Bank 3 (gfx) has 3 bytes free in Loom and Indy 3.

saveLoadVars (0xA7), against ScummVM's o4_saveLoadVars / saveVars / loadVars:
the sub-op parse is the same as ScummVM's (1 variable range, 2 string range,
3 file name, 4 stop, 0x1F close). ScummVM itself does nothing for sub-op 1
(it only logs "stub saveVars"), so the variable ranges are correctly ignored
here. Only sub-op 2 does anything there:

- Indy 3 IQ points: string 7 (73 bytes, one per puzzle) is written to a file
  by save (episode IQ, ids 7..7) and read back by load (series IQ, ids 9..9,
  into string 7). The IQ scripts (script 9, room 14 scripts 204-206) work on
  that string with setStringChar / getStringChar.
- Saved-game names: load with a range 10..19 (Loom 9..18) fills each string
  with the name of saved game slot-a+1 (characters outside 32..122, and '@',
  shown as '_'; an empty string when there is no such save), which is what
  the save screen lists.

Neither is done here, and both need more than code space: the IQ string is 73
bytes (the string table has 4 x 15), and the names need a name in each save
file's header plus a way to read just that header from the disk for ten slots
(the saves today are an unnamed blob per slot: `vm_save_game(slot)`). So the
Indy 3 save screen lists empty names and its IQ points are not kept between
runs. A plan, if wanted: a 16-byte name field in the save header written from
string 10+slot, a header-only read for the list, and a second small file for
the IQ string; about 400 bytes of code (disk code is in banks with free
space) and 90 bytes of data.
