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
| `$FF 5` verb name in text | few | **done** (`v3_text_escape`, bank 5) |
| stringOps / getStringWidth storage | Indy 80/18, Loom 16/1 | **done** (`script_v3_str.c`, low code window): sized strings (ScummVM semantics, 14 slots, malloc'd); width is 8 pixels a character; `$FF 7` in print text shows a string |
| drawBox | Indy 117, Loom 16 | **done** (`script_v3_text.c`): up to 6 filled boxes are kept and redrawn over the picture each frame, dropped on a room change; corners are swapped and clipped as ScummVM does; four boxes are kept, a fifth replaces the newest (no merge), x rounded to a pixel pair |
| oldRoomEffect | Indy 26, Loom 23 | **done (not seen on a screen)**: effects 1-4 are ScummVM's box/iris wipes and 128 an 8x4 dissolve, in and out (`script_v3_fx.c`, bank 5; host-tested for full coverage); others cut. Used once per room change. Old note: **approximated**: any non-zero effect makes the next room change a wipe in from the left (20 steps of 16 pixels; the old picture is blanked); no effect is a cut. Not looked at on a screen |
| saveLoadVars / save game | Indy 4–7 | **done** (`script_v3_save.c`, bank 5): saved-game names (string ranges) and Indy 3 IQ file (slot 13); variable ranges are stubs, as in ScummVM |
| image verbs | none used | not needed |
| sentence freeze count | few | **done**: each queued sentence has a freeze count (freezeScripts raises, unfreeze lowers); a frozen top sentence waits, and waitForSentence follows ScummVM |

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
bytes now: Loom 67, Indy 3 4; low window 11 (zak 1,252, mm 1,196); fixed code has 7. drawBox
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
(it only logs "stub saveVars"), so the variable ranges are ignored here too.
Sub-op 2 is done (`script_v3_save.c`, in the new code bank 5):

- Saved-game names: a save writes the name the script put in string
  slot + 9 (Loom: slot + 8) into 16 bytes after the version byte (saves are
  version 1 for v3: older v3 saves do not load). A load of strings a..b fills
  string n with the name of saved game n - a + 1 (characters outside 32..122
  and '@' shown as '_'; empty for no such game), as ScummVM's loadVars does.
- Indy 3 IQ points: string 7 (73 bytes) is saved by a (7,7) save and loaded
  by a (9,9) load, as ScummVM does (the episode string is written, the series
  one is read back into string 7). They go in save slot 13 of the save disk.
  ScummVM's updateIQPoints merge is done too (see below).

Strings (stringOps) are ScummVM-style sized strings from the engine's arena
(script_v3_str.c, low window): createString makes one of the size asked
(plus the 2 bytes of safety area), loadString one of 32 (cut), copyString one
of the source's size; 14 live at once. Escapes inside a loaded string are not
kept; `$FF 7` in text shows a string.

Code bank 5 (v3): the resource heap is 48K ($22-$27) and its two last blocks
($28-$29) are bank 5, linked with `banklink.py --bank5-block 0x28` (v2 uses
bank 5 for the xSID at $3D-$3E). `res_init` marks heap pages 192-255 active
so they are never used. Only `vm_save_vars_strings` is in it so far: a new
entry point from another bank needs a 6-byte thunk, and fixed code has 1 byte
free. Indy 3 has 4 bytes free in bank 1, 21 in bank 0, 11 in the low window.
Nothing has been run: the smaller heap in particular needs a look at the
largest rooms and costumes of both games.


## Talk timing
v3 uses ScummVM's rule: 60 ticks plus variable 37 (VAR_CHARINC, owned by the game scripts) per printed character. The +/- keys still change `message_speed`, which v3 no longer reads.

## Gap-fixing round (after the audit)

- Print escapes: `$FF 4/5/6/7` (number, verb name, actor/object name, string) are expanded by
  `v3_text_escape` (bank 5). Verb names match the verb's id and skip saved verbs.
- loadString: the string is sized to its length (two passes over the script bytes); no 32-character cut.
- Indy 3 IQ: `updateIQPoints` (merge the episode's points into the series file, set variable 245)
  runs after the game's IQ save and load. ScummVM also runs it after every script 125; here that
  would ask for the save disk in the middle of play, so a gain is written at the next IQ save.
  "i" shows variables 244 and 245 (the series' never below the episode's), without disk access.
- Screen shake (roomOps 5 and 6): ScummVM's line pattern through the GIME's vertical offset,
  with 192 lines shown meanwhile (Loom 200).
- Moved `input.c` into bank 5 for v3 builds, freeing about 1,000 bytes of fixed code (974 free now:
  room for ~160 thunks). **The frame hook now calls `input_update` through a thunk from the IRQ**,
  as it already does for the sound tick; not run on hardware.
- Still open: effect 129 (no effect), the exact dissolve and scroll effects, overhead text,
  drawBox clip/swap/merge, `$FF` escapes kept inside loaded strings, the sentence freeze count.
  Bank 3 (3 bytes free) and Indy 3's bank 1 (12 free) are the limit for these.

- Later in the round: `-fomit-frame-pointer` is on (about 1.7K more code room); room effects, drawBox
  swap/clip and the sentence freeze count done. Overhead text: ScummVM's v3 games never set it
  (none of the print sub-ops in Loom and Indy 3 use it), so it is left out on purpose.
- Open: `$FF` escapes inside loaded strings (dropped), drawBox merge, a fade-out only when the
  room came in with an effect (here it follows the effect set), the scroll effects 130-135 (v5/v6 only).

## "Not checked" items, compared with ScummVM (17 Nov 2026)

Matches ScummVM (read against `Actor_v3::walkActor`, `findPathTowardsOld`, `getGates`,
`getNextBox`, `startAnimActor`/`increaseAnim`, `setupActorScale`): walk-box path finding, walking,
direction remap, animation and sound-counter logic. Two ScummVM workarounds were missing and are
added: Indy 3 room 46's box matrix (`walkbox_get_next_box`) and Henry's scale 0x50 (`actor_draw`).
Charset widths are a fixed-grid design deviation (the CoCo draws on a character grid), not a bug.

**Found: the engine's own variables, input and sentence handling were v2's.** The v3 builds
(`GAME_MM` set) reused the v2 engine variable numbers and the v2 input script, and none of this had
been run, only the scripts' opcodes:

- engine-written variables used v2 numbers (camera limits 23/24, timer 25, talk actor 41, mouse
  30/31, cursor state 21, lights 12, ...), which in v3 are other variables (last sound, cutscene key,
  talk actor 25, camera 17/18, tmr_2, ...). Now `vm.h` has a v3 enum with ScummVM's numbers
  (`setupScummVars`): ego 1, camera 2, room 4, tmr 11-13, music timer 14, camera min/max 17/18
  (pixels), timer next 19, virtual mouse 20/21, room resource 22, last sound 23, cutscene key 24,
  talk actor 25, entry/exit scripts 28-31, verb/sentence scripts 32/33, mouse 44/45, timers 46/47.
  Lights are variable 9, as v5's (11 on, 12 flashlight). `VAR_CAMERA_X` and the limits are pixels.
- clicks and keys started script 4 with v2 variables. v3 now follows ScummVM `checkExecVerbs` /
  `runInputScript`: the verb script (var 32) runs with (area, value, mode): 1 verb or interface,
  2 scene, 4 key; verbs' shortcut keys; the cutscene key; clicks need userPut on.
- sentences: `execute_sentence_stack` runs the sentence script (var 33) with (verb, noun1, noun2),
  unless it is already running unfrozen (ScummVM `checkAndRunSentenceScript`).
- per loop: VAR_TIMER, VAR_TIMER_TOTAL, TMR_1..3 (+ Indy 3's 39-41) grow by the elapsed jiffies; the
  music timer (14) is reset on startSound and grows while music plays; `VAR_LAST_SOUND` is set.
- rooms: camera limits set per room (160, width-160), the game's entry/exit scripts (28/29/30/31)
  run around the room's, and the v2 "script 5 after a room change" is not run in v3.
- initial values as ScummVM's `resetScummVars`: video mode 13, lights 11, actors 13; Loom 39=80, 40=1400.
- removed from v3 builds (their sentence line, inventory and verb selection are the scripts'):
  `select_verb`, `select_inventory`, the v2 `handle_input`; bank 0 gained about 900 bytes.

Follow-up: the restart key (the CoCo's `8` key, which input.c reports as F8; then the language's yes key), the help key and a "paused" line
now exist in v3 (text on the top row, cleared after). `VAR_MACHINE_SPEED` stays 0 because ScummVM
leaves it 0 for v3 (only Zak v2 and HE games set it). Verb hit testing by character cell is the
same as ScummVM's for this port's cell-aligned verbs. None of it has run, on hardware or in an
emulator; the text positions for the pause, restart and help screens are the least certain.

The CoCo's `1`-`5` keys (reported as F1-F5) are passed to v3 scripts as ScummVM's 315-319, so F5 reaches the save/load menu script.

## The five known gaps, revisited

- `$FF` escapes inside loaded strings: **done**. loadString keeps the raw bytes (escape, code and a
  variable word), as ScummVM does, and `$FF 7` expands them when the string is printed (nested
  strings to depth 3). getStringWidth still counts to the first zero byte.
- drawBox merge: **done as far as it goes**: a new box drops every kept box it fully covers; with
  four still kept the newest is replaced. (ScummVM paints into the picture, so it has no limit.)
- Effect 129: **not a gap**. In ScummVM's fadeIn 129 does nothing and in fadeOut it shows a black
  screen; here the picture is cut in, and every fade-out blanks the play area, so they match.
- Fade-out gating: **not a gap**. ScummVM fades out when the screen was faded in and the out effect
  is non-zero; a fade-out here runs when an out effect was set, once.
- Scroll effects 130-133 and dissolves 134/135: **not used**. Reading the scripts of the games you
  supplied (descumm dumps of the full Loom, the Loom demo and Indy 3: 3,000+ scripts), every
  oldRoomEffect sets one of these (in / out): 0/129, 128/0, 129/0, 1/1, 129/129, plus one
  fade-in opcode (0xDC) in Indy 3 that takes the value from a variable. So the effects used are
  none, the iris wipe (1), the dissolve (128) and 129, all of which are implemented. The scroll
  effects are not asked for by these games. (The one variable fade-in is unchecked: its value
  is decided at run time.)
Indy 3's bank 1 has 17 bytes free after this; Loom's 75.

### Which ScummVM games use these effect codes (read from its source)

- Scroll effects 130-133: ScummVM's own comment in `scrollEffect` says "this effect is only present
  in v5 and v6". Not v3.
- 128 (dissolve): picked by game in `dissolveEffectSelector`: CD Loom 1x1 pixels, PC Engine Loom 8x8,
  Macintosh v3 a box wipe, everything else (EGA Loom, Indy 3 DOS and Amiga) the 8x4 dissolve built here.
- 134/135 (pixel and column dissolves): reached only through fadeIn/fadeOut by number, none of
  the v3 games' scripts set them.
- Corrections to the room-effect behaviour, from the same source: `_switchRoomEffect` and
  `_switchRoomEffect2` stay set until a script changes them (they are not used once), the in-effect is
  latched when the old room goes out (`_newEffect`), and `oldRoomEffect` with 0 only fades in now. All
  three are now done that way (`gfx_coco.c`, `script_v3.inc`).

## Static analysis of the v3 code (17 Nov 2026)

clang's static analyzer and clang-tidy (bugprone, cert, analyzer checks) and gcc -Wall -Wextra
-Wshadow -Warray-bounds -Wnull-dereference, run on script.c, vm.c, actor.c, walk_box.c, the
script_v3_*.c files, objects_v3.c and input.c, built with the v3 defines (host int is 32 bits and
pointers are 64, so the pointer-width and conversion warnings were ignored).

- Nothing found that is a defect on the target: no uninitialised reads, no use after free, no
  out-of-bounds with constant indexes, no format errors. The one analyzer "null argument" (vm.c
  verb_new) follows `fatal_error`, which does not return on the target.
- Dead stores and unused locals (vm.c `cur_pc`, `heap_obj_huge`, `filename`, `redraw_needed`,
  `entries`; actor.c `height`; script.c `savegame_filename`): shared with v2, left alone. One
  of mine, a dead store of `room_hdr` in the entry-script code, is removed.
- Not checked by bounds in the code, because the games never need it: bit variable numbers past
  2,047 (`v3_bitvars` is 256 bytes), variable numbers past 255 (ScummVM has 800 variables; the
  Loom scripts here use up to 213 and Indy 3's IQ variable is 245), loadString text over 255
  bytes (the length counter is 8 bits).
- Limits of this: the analysis is host-side, the code has not run on the target, and the descumm
  dumps of Indy 3 used for the room effect check have about 4% of lines it cannot decode.
