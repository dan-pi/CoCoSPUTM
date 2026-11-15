# The Loom demo's script instructions: v3 against v2

From the demo's 85 scripts (global and room: entry, exit, local; descumm -3)
and ScummVM's opcode tables (v3 = ScummEngine_v5's table with the v4 and v3
overrides; v2 = ScummEngine_v2's). 97 opcode bytes used (the high bits
pick variable operands), 67 handlers. Object verb scripts not counted yet.

## The same handler in ScummVM's v2 and v3 (23): shared code
setBoxFlags (o3), actorFollowCamera, animateActor, breakHere, decrement,
delayVariable, equalZero, getRandomNr, increment, isEqual, isNotEqual,
isScriptRunning, isSoundRunning, jumpRelative, loadRoom, move, notEqualZero,
print, setVarRange, startSound, stopObjectCode, stopSound, walkActorToActor

## The same job, v2 has its own handler (29): operands or behaviour differ
waitForSentence (o3), actorOps, add, cutscene, delay, drawObject,
endCutscene, findObject, getActorWalkBox, getActorX, getActorY, ifClassOfIs,
isGreater, isGreaterEqual, isLess, lights, loadRoomWithEgo, panCameraTo,
putActor, putActorAtObject, putActorInRoom, resourceRoutines, roomOps,
setCameraAt, stopScript, subtract, verbOps, walkActorTo, walkActorToObject

## Another instruction at the same opcode in v2 (19 bytes): new table entries
| op | uses | v3 | v2 there |
|----|-----:|----|----------|
| 07, 87 | 12 | setState | setStateIntrinsicOn |
| 0A, 2A, 4A | 79 | startScript | assignVarWordIndirect, addIndirect, chainScript |
| 1A | 160 | move (segafix variant) | move |
| 27 | 7 | stringOps | setStateLocked |
| 2C | 5 | cursorCommand | assignVarByte |
| 37 | 1 | startObject | setStatePickupable |
| 42 | 1 | chainScript | startScript |
| 5C | 1 | oldRoomEffect (o4) | dummy |
| 5D, DD | 50 | setClass | ifClassOfIs |
| 60 | 2 | freezeScripts | cursorCommand |
| 6B | 1 | debug | dummy |
| 6C | 1 | getActorWidth | getObjPreposition |
| 6E | 1 | stopObjectScript | dummy |
| 97 | 3 | and | setStateTouchable |
| AE | 54 | wait | waitForMessage |

So for script_ops_v3.h: 23 entries as they are, about 29 v3 versions of
handlers the engine has (decoding v5-style operands), and about 15 new ones.
