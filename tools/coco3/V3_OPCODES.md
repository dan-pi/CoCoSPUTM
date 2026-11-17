# SCUMM v3 script instructions: what Loom and Indy 3 use

Every script of the Loom demo, Loom and Indiana Jones and the Last Crusade
(EGA): global, room (entry, exit, local) and the objects' verb scripts
(`v3data.py --scripts`, then descumm -3), each opcode byte mapped to
ScummVM's handler (v3: ScummEngine_v5's table with the v4, v3 and v3old
overrides; v2: ScummEngine_v2's).

- Loom demo: 1,624 instructions, 67 handlers
- Loom: 25,145 instructions, 86 handlers
- Indy 3: 18,216 instructions, 104 handlers
- together: 104 handlers: 37 the same as v2's, 40 with a v2 handler of their own (operands or behaviour differ), 27 new in v3.

Status: **done** = a v3 handler in `src/script_v3.inc`; **as v2** = the shared v2 handler serves; the rest say what is approximated.
Nothing here has been run yet (no emulator testing).

| Handler | ScummVM v2 | Loom demo | Loom | Indy 3 | Status |
|---|---|---:|---:|---:|---|
| breakHere | shared | 117 | 4019 | 945 | as v2 |
| move_segafix | new in v3 | 161 | 1805 | 1357 | done |
| stopObjectCode | shared | 87 | 1424 | 1737 | as v2 |
| startScript | v2 has its own | 81 | 1694 | 1107 | recursive and freeze-resistant flags supported; nested freeze counts remain open |
| animateActor | shared | 92 | 1834 | 611 | as v2 |
| print | shared | 32 | 1183 | 488 | done (v3 sub-op list and $FF escapes; one dialog line, colour honoured) |
| isEqual | shared | 53 | 557 | 1029 | done |
| wait | new in v3 | 57 | 1160 | 220 | done |
| jumpRelative | shared | 55 | 536 | 840 | as v2 |
| setClass | new in v3 | 50 | 942 | 293 | done |
| putActor | v2 has its own | 59 | 664 | 407 | done |
| putActorInRoom | v2 has its own | 51 | 884 | 165 | done |
| drawObject | v2 has its own | 46 | 639 | 390 | done |
| actorOps | v2 has its own | 57 | 716 | 296 | done |
| increment | shared | 43 | 773 | 217 | as v2 |
| isLess | v2 has its own | 39 | 682 | 305 | done |
| equalZero | shared | 27 | 623 | 192 | as v2 |
| resourceRoutines | v2 has its own | 64 | 406 | 314 | done |
| notEqualZero | shared | 15 | 435 | 251 | as v2 |
| walkActorTo | v2 has its own | 48 | 492 | 117 | done |
| printEgo | shared | 0 | 0 | 632 | done (as print) |
| move | shared | 26 | 330 | 208 | as v2 |
| delay | v2 has its own | 37 | 118 | 403 | done |
| cutscene | v2 has its own | 11 | 246 | 290 | done |
| setState | new in v3 | 12 | 184 | 333 | done |
| endCutscene | v2 has its own | 11 | 246 | 182 | done |
| stopScript | v2 has its own | 3 | 194 | 169 | as v2 |
| roomOps | v2 has its own | 2 | 138 | 205 | scroll, colour and screen supported; scale/intensity/save/fade operands consumed, effects incomplete |
| loadRoomWithEgo | v2 has its own | 6 | 85 | 241 | done (arrival point from the v3 header, in pixels) |
| verbOps | v2 has its own | 76 | 74 | 174 | done (image verbs not drawn; the games use text verbs) |
| setVarRange | shared | 33 | 140 | 113 | as v2 |
| isScriptRunning | shared | 5 | 157 | 121 | as v2 |
| startSound | shared | 4 | 5 | 247 | as v2 |
| loadRoom | shared | 9 | 158 | 80 | as v2 |
| ifState | new in v3 | 0 | 0 | 232 | done |
| ifClassOfIs | v2 has its own | 6 | 101 | 123 | done |
| setBoxFlags | shared | 2 | 137 | 91 | as v2 |
| isGreater | v2 has its own | 22 | 77 | 121 | done |
| expression | new in v3 | 0 | 6 | 202 | done |
| isNotEqual | shared | 17 | 93 | 88 | done |
| setCameraAt | v2 has its own | 2 | 166 | 21 | done |
| add | v2 has its own | 6 | 97 | 78 | done |
| cursorCommand | v2 has its own | 5 | 34 | 138 | done |
| stopMusic | shared | 0 | 3 | 170 | as v2 |
| chainScript | v2 has its own | 1 | 94 | 55 | done |
| getDist | shared | 0 | 6 | 131 | as v2 |
| stopSound | shared | 2 | 17 | 116 | as v2 |
| drawBox | new in v3 | 0 | 16 | 117 | operands match ScummVM; draws nothing yet |
| getActorX | v2 has its own | 1 | 77 | 54 | done |
| waitForActor | v2 has its own | 0 | 0 | 130 | done |
| getRandomNr | shared | 8 | 63 | 52 | as v2 |
| startObject | new in v3 | 1 | 7 | 111 | passes arguments to object-script locals |
| beginOverride | v2 has its own | 0 | 54 | 56 | done |
| isGreaterEqual | v2 has its own | 2 | 26 | 78 | done |
| stringOps | new in v3 | 7 | 16 | 80 | operands match ScummVM; no string storage yet |
| setOwnerOf | v2 has its own | 0 | 2 | 95 | done (also writes the object table's owner) |
| isLessEqual | v2 has its own | 0 | 33 | 61 | done |
| subtract | v2 has its own | 11 | 40 | 40 | done |
| doSentence | v2 has its own | 0 | 0 | 89 | done |
| faceActor | shared | 0 | 46 | 40 | as v2 |
| walkActorToObject | v2 has its own | 7 | 34 | 40 | done (walk-to point in pixels from the v3 header) |
| getActorY | v2 has its own | 1 | 55 | 20 | done |
| getActorRoom | shared | 0 | 0 | 71 | as v2 |
| lights | v2 has its own | 13 | 37 | 17 | checked: operands as ScummVM |
| delayVariable | shared | 2 | 12 | 51 | done |
| getActorWalkBox | v2 has its own | 6 | 47 | 11 | as v2 |
| ifNotState | new in v3 | 0 | 2 | 60 | done |
| stopObjectScript | new in v3 | 1 | 1 | 59 | done |
| startMusic | shared | 0 | 0 | 59 | as v2 |
| putActorAtObject | v2 has its own | 2 | 36 | 19 | done (pixels; (240,120) when the object is not in the room) |
| getObjectOwner | shared | 0 | 0 | 57 | as v2 |
| walkActorToActor | shared | 8 | 11 | 34 | as v2 |
| findObject | v2 has its own | 3 | 3 | 45 | done |
| setObjectName | shared | 0 | 19 | 32 | as v2 |
| oldRoomEffect | new in v3 | 1 | 23 | 26 | operands match ScummVM; no effect (no fade yet) |
| decrement | shared | 4 | 23 | 16 | as v2 |
| panCameraTo | v2 has its own | 4 | 21 | 17 | done |
| pickupObject | v2 has its own | 0 | 0 | 36 | done |
| actorFollowCamera | shared | 1 | 5 | 29 | as v2 |
| isSoundRunning | shared | 1 | 3 | 27 | as v2 |
| freezeScripts | new in v3 | 2 | 5 | 24 | script-slot freeze depth and forced freeze supported (depth limit 15); sentence freezes remain open |
| getActorWidth | new in v3 | 1 | 0 | 27 | done |
| getActorElevation | v2 has its own | 0 | 8 | 16 | done |
| getClosestObjActor | shared | 0 | 0 | 23 | as v2 |
| saveRestoreVerbs | new in v3 | 0 | 0 | 20 | done (save, restore, delete, as ScummVM) |
| getStringWidth | new in v3 | 0 | 1 | 18 | operands match ScummVM; returns 0 (no strings yet) |
| getActorFacing | shared | 0 | 1 | 17 | done (old-style direction 0–3) |
| and | new in v3 | 3 | 11 | 1 | done |
| waitForSentence | v2 has its own | 1 | 0 | 14 | done (waits on script variable 33; no freeze count) |
| or | new in v3 | 0 | 3 | 10 | done |
| saveLoadGame | shared | 0 | 5 | 7 | as v2 |
| divide | new in v3 | 0 | 7 | 5 | done |
| getVerbEntrypoint | new in v3 | 0 | 0 | 12 | done |
| getActorMoving | shared | 0 | 4 | 7 | as v2 |
| debug | new in v3 | 1 | 1 | 8 | done |
| multiply | new in v3 | 0 | 8 | 2 | done |
| pseudoRoom | shared | 0 | 0 | 7 | as v2 |
| saveLoadVars | new in v3 | 0 | 2 | 4 | sub-ops parsed as ScummVM; its variable ranges are stubs there too; string ranges (IQ points, save names) not implemented, see V3_COMPLETENESS.md |
| systemOps | new in v3 | 0 | 2 | 3 | done |
| getActorCostume | shared | 0 | 1 | 4 | as v2 |
| findInventory | new in v3 | 0 | 0 | 4 | done |
| getInventoryCount | new in v3 | 0 | 0 | 4 | done |
| actorFromPos | v2 has its own | 0 | 0 | 3 | done (pixel words, the ego too, not the untouchable) |
| isActorInBox | new in v3 | 0 | 0 | 2 | done |

## Audit against ScummVM (object header and the unchecked handlers)

The previous audit compared the handlers above with ScummVM's `o5_*`, `o3_*` and `o4_*`. A further opcode-by-opcode verification is in progress; a listed status is not proof of full behavioural equivalence.
What it found:

- **The v3 object code header is not v2's.** Walk-to is two little-endian
  words in *pixels* (bytes 11-14), the direction and height share byte 15
  and the name offset is byte 16; the old struct read bytes 11-14 as
  8-pixel cells and took the walk-to y byte for the height. `struct
  object_code` now has the v3 layout under `SCUMM_V3` (`OBJ_WALK_X/Y`), and
  everything that read the walk-to point (loadRoomWithEgo, walkActorToObject,
  putActorAtObject, the proximity/position helpers, drawObject, which moves
  the walk-to point with the object) uses it. The object's image height and
  name come from the right bytes now.
- saveRestoreVerbs saves and restores (a hidden verb keeps its save id and
  state), actorFromPos takes pixel words and includes the ego, setOwnerOf
  keeps the object table in step with the VM's mirror, waitForSentence waits
  on script variable 33 as ScummVM does.
- Still open: drawBox, stringOps storage, getStringWidth, saveLoadVars storage and IQ points, room scale/save/fade operations, oldRoomEffect (the
  fades) and image verbs; the sentence freeze count is not modelled.
