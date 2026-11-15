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

Status: **done** = a v3 handler in `src/script_v3.inc`; **as v2** = the shared v2 handler serves.

| Handler | ScummVM v2 | Loom demo | Loom | Indy 3 | Status |
|---|---|---:|---:|---:|---|
| breakHere | shared | 117 | 4019 | 945 | as v2 |
| move_segafix | new in v3 | 161 | 1805 | 1357 | done |
| stopObjectCode | shared | 87 | 1424 | 1737 | as v2 |
| startScript | v2 has its own | 81 | 1694 | 1107 | done |
| animateActor | shared | 92 | 1834 | 611 | as v2 |
| print | shared | 32 | 1183 | 488 | as v2 |
| isEqual | shared | 53 | 557 | 1029 | as v2 |
| wait | new in v3 | 57 | 1160 | 220 | done |
| jumpRelative | shared | 55 | 536 | 840 | as v2 |
| setClass | new in v3 | 50 | 942 | 293 | done |
| putActor | v2 has its own | 59 | 664 | 407 | done |
| putActorInRoom | v2 has its own | 51 | 884 | 165 |  |
| drawObject | v2 has its own | 46 | 639 | 390 |  |
| actorOps | v2 has its own | 57 | 716 | 296 |  |
| increment | shared | 43 | 773 | 217 | as v2 |
| isLess | v2 has its own | 39 | 682 | 305 |  |
| equalZero | shared | 27 | 623 | 192 | as v2 |
| resourceRoutines | v2 has its own | 64 | 406 | 314 |  |
| notEqualZero | shared | 15 | 435 | 251 | as v2 |
| walkActorTo | v2 has its own | 48 | 492 | 117 | done |
| printEgo | shared | 0 | 0 | 632 | as v2 |
| move | shared | 26 | 330 | 208 | as v2 |
| delay | v2 has its own | 37 | 118 | 403 | done |
| cutscene | v2 has its own | 11 | 246 | 290 |  |
| setState | new in v3 | 12 | 184 | 333 | done |
| endCutscene | v2 has its own | 11 | 246 | 182 |  |
| stopScript | v2 has its own | 3 | 194 | 169 |  |
| roomOps | v2 has its own | 2 | 138 | 205 |  |
| loadRoomWithEgo | v2 has its own | 6 | 85 | 241 |  |
| verbOps | v2 has its own | 76 | 74 | 174 |  |
| setVarRange | shared | 33 | 140 | 113 | as v2 |
| isScriptRunning | shared | 5 | 157 | 121 | as v2 |
| startSound | shared | 4 | 5 | 247 | as v2 |
| loadRoom | shared | 9 | 158 | 80 | as v2 |
| ifState | new in v3 | 0 | 0 | 232 |  |
| ifClassOfIs | v2 has its own | 6 | 101 | 123 | done |
| setBoxFlags | shared | 2 | 137 | 91 | as v2 |
| isGreater | v2 has its own | 22 | 77 | 121 |  |
| expression | new in v3 | 0 | 6 | 202 |  |
| isNotEqual | shared | 17 | 93 | 88 | as v2 |
| setCameraAt | v2 has its own | 2 | 166 | 21 | done |
| add | v2 has its own | 6 | 97 | 78 |  |
| cursorCommand | v2 has its own | 5 | 34 | 138 |  |
| stopMusic | shared | 0 | 3 | 170 | as v2 |
| chainScript | v2 has its own | 1 | 94 | 55 | done |
| getDist | shared | 0 | 6 | 131 | as v2 |
| stopSound | shared | 2 | 17 | 116 | as v2 |
| drawBox | new in v3 | 0 | 16 | 117 |  |
| getActorX | v2 has its own | 1 | 77 | 54 | done |
| waitForActor | v2 has its own | 0 | 0 | 130 |  |
| getRandomNr | shared | 8 | 63 | 52 | as v2 |
| startObject | new in v3 | 1 | 7 | 111 |  |
| beginOverride | v2 has its own | 0 | 54 | 56 |  |
| isGreaterEqual | v2 has its own | 2 | 26 | 78 |  |
| stringOps | new in v3 | 7 | 16 | 80 |  |
| setOwnerOf | v2 has its own | 0 | 2 | 95 |  |
| isLessEqual | v2 has its own | 0 | 33 | 61 |  |
| subtract | v2 has its own | 11 | 40 | 40 |  |
| doSentence | v2 has its own | 0 | 0 | 89 |  |
| faceActor | shared | 0 | 46 | 40 | as v2 |
| walkActorToObject | v2 has its own | 7 | 34 | 40 |  |
| getActorY | v2 has its own | 1 | 55 | 20 | done |
| getActorRoom | shared | 0 | 0 | 71 | as v2 |
| lights | v2 has its own | 13 | 37 | 17 |  |
| delayVariable | shared | 2 | 12 | 51 | as v2 |
| getActorWalkBox | v2 has its own | 6 | 47 | 11 |  |
| ifNotState | new in v3 | 0 | 2 | 60 |  |
| stopObjectScript | new in v3 | 1 | 1 | 59 |  |
| startMusic | shared | 0 | 0 | 59 | as v2 |
| putActorAtObject | v2 has its own | 2 | 36 | 19 |  |
| getObjectOwner | shared | 0 | 0 | 57 | as v2 |
| walkActorToActor | shared | 8 | 11 | 34 | as v2 |
| findObject | v2 has its own | 3 | 3 | 45 |  |
| setObjectName | shared | 0 | 19 | 32 | as v2 |
| oldRoomEffect | new in v3 | 1 | 23 | 26 |  |
| decrement | shared | 4 | 23 | 16 | as v2 |
| panCameraTo | v2 has its own | 4 | 21 | 17 | done |
| pickupObject | v2 has its own | 0 | 0 | 36 |  |
| actorFollowCamera | shared | 1 | 5 | 29 | as v2 |
| isSoundRunning | shared | 1 | 3 | 27 | as v2 |
| freezeScripts | new in v3 | 2 | 5 | 24 |  |
| getActorWidth | new in v3 | 1 | 0 | 27 |  |
| getActorElevation | v2 has its own | 0 | 8 | 16 |  |
| getClosestObjActor | shared | 0 | 0 | 23 | as v2 |
| saveRestoreVerbs | new in v3 | 0 | 0 | 20 |  |
| getStringWidth | new in v3 | 0 | 1 | 18 |  |
| getActorFacing | shared | 0 | 1 | 17 | as v2 |
| and | new in v3 | 3 | 11 | 1 |  |
| waitForSentence | v2 has its own | 1 | 0 | 14 |  |
| or | new in v3 | 0 | 3 | 10 |  |
| saveLoadGame | shared | 0 | 5 | 7 | as v2 |
| divide | new in v3 | 0 | 7 | 5 |  |
| getVerbEntrypoint | new in v3 | 0 | 0 | 12 |  |
| getActorMoving | shared | 0 | 4 | 7 | as v2 |
| debug | new in v3 | 1 | 1 | 8 | done |
| multiply | new in v3 | 0 | 8 | 2 |  |
| pseudoRoom | shared | 0 | 0 | 7 | as v2 |
| saveLoadVars | new in v3 | 0 | 2 | 4 |  |
| systemOps | new in v3 | 0 | 2 | 3 |  |
| getActorCostume | shared | 0 | 1 | 4 | as v2 |
| findInventory | new in v3 | 0 | 0 | 4 |  |
| getInventoryCount | new in v3 | 0 | 0 | 4 |  |
| actorFromPos | v2 has its own | 0 | 0 | 3 |  |
| isActorInBox | new in v3 | 0 | 0 | 2 |  |
