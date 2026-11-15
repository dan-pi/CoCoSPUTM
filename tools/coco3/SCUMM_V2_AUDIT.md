# SCUMM V2 / V3 sharing audit

Project baseline: `d7f9bcf3` (the shared Zak/MM engine after PR #24).
Reference: ScummVM commit `b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b`, read on 15 November 2026. This is a source
comparison, not an original-interpreter execution trace or a gameplay test.
The targets here are the English Amiga V2 games; using C64 music resources
does not change the interpreter version. V3 integration remains separate.

## Findings and merge decisions

| Area | Current fork difference | Reference behaviour | Decision |
| --- | --- | --- | --- |
| Scheduling and child scripts | MM has an ordered slot table, parent links and execution counts; Zak scans slots and guards reuse | `runAllScripts` scans slots; nested callers are restored only if their identity/state remains valid. `executeScript` sets `didexec` only above V2 | Share a version-aware scheduler after event-trace tests. MM's bookkeeping is not a different resource format; do not equate Zak reuse flags with V3 `didexec` |
| Timers | MM adds a tick and tests `> 0`; Zak tests `>= 0`. The delay reader sign-extends 24 bits | `o2_delay` complements an unsigned 24-bit operand; paused countdowns resume below zero | Fixed here: one clock/expiry path and a V2-specific delay-counter reader |
| Actor walking | MM starts step accumulators at full deltas; Zak at half deltas | V2 initializes fractions from its step quotients; V3 has additional movement rules | Build differential movement traces before replacing either path. Keep V2/V3 leg and facing rules explicit |
| Direction/player rules | MM's simplified direction path and selected-actor predicate differ from Zak's | V2 direction uses box-mode tables. The selected-actor exception in `isPlayer` is specifically MM V1; V2 uses variables 42/43 | Unify the V2 rules after tests across all box modes and player ranges; retain the V1 exception as a version/profile feature if V1 is supported |
| Costumes | MM caches command pointers; Zak caches offsets and handles sound counters | Classic loader shares frame/command interpretation, with version/format branches; V2 and V3 use byte-sized command offsets | A common offset-based runtime is appropriate for the target classic costumes. Preserve special commands, sound triggers and palette behaviour; do not convert resource bytes merely to conceal fork differences |
| Room changes | MM resets camera to the left edge and redraws immediately; Zak preserves/clamps the camera and defers reveal | `startScene` resets sentence/actors/resources for both. The automatic horizontal camera reset is for versions above V2 | Share transition ordering with a V2 camera policy and explicit V3 override. Separate CoCo fades/presentation from script semantics |

The two V2 games should share these interpreter algorithms. Actor counts,
resource/script limits, actual opcode availability, game-specific fixes and
serialized save layouts remain profile/compatibility concerns. Removing a
`GAME_MM` guard is not evidence that its replacement follows SCUMM.

## Timer correction: representation and evidence

ScummVM's V2 encoded operand `E` means `D = 0xFFFFFF - E` ticks. Its countdown
resumes after subtraction makes `D < 0`. This port counts upward from
`N = -D - 1`, so it must resume at `N >= 0`.

Consequently the delay reader must produce `E - 0x1000000` for every operand,
not merely sign-extend bit 23. The new `read_v2_delay_counter` always returns
an initial counter in `[-16777216, -1]` and consumes exactly three bytes.

The CoCo frame hook already converts five PAL frames into six logical ticks.
The common VM timer now consumes that elapsed count unchanged. It still
updates only exactly-waiting slots, leaving frozen and other states untouched.
No scheduler or save-structure fields changed.

Native C characterisation of the previous bodies, for one-tick updates:

| Delay D | Reference / corrected ticks | Old Zak | Old MM with ntsc=1 | Old MM with ntsc=0 |
| --- | ---:| ---:| ---:| ---:|
| 0 | 1 | 1 | 2 | 1 |
| 2 | 3 | 3 | 4 | 2 |
| 10 | 11 | 11 | 12 | 6 |
| 30 | 31 | 31 | 32 | 16 |

The compiled CoCo VM never assigns `ntsc`, so zero-initialized BSS selects
its old extra-tick path. The correction intentionally changes MM timing.
The unused symbol remains for upstream startup compatibility.

For `E=000000`, the old reader returned zero instead of `-16777216`;
for `E=7FFFFF`, it returned `8388607` instead of `-8388609`. Short-delay
operands such as `FFFFFE` and `FFFFFF` keep their existing counters.

## Validation and remaining work

Five native C regression tests compile the actual changed helpers for both
games. They cover delay boundaries and deterministic random samples, operand
consumption, reference expiry thresholds, accumulated PAL/logical ticks,
frozen/nonwaiting slots, and variable-delay counter initialization. These
validate timer calculations, not the surrounding scheduler or sound hardware.

The existing native/static suites are also run. Both games compile, link,
pass map checks and package with default audio, real xSID and SSC music with
FM+ disabled. No emulator or full playthrough was used.

The scheduler, classic costume runtime, walking/direction helpers and core room
transition paths are now shared. Object drawing, sentence dispatch and V2
cutscene restoration are also shared. See V2_SCHEDULER.md, V2_COSTUMES.md,
V2_WALKING_ROOMS.md, V2_OBJECTS.md and V2_SENTENCES.md for changes and focused
validation. MM's serialized
scheduler fields remain for save compatibility. Progressive room decoding is
also retained for both games.

Remaining game branches include palette/presentation, resource/opcode formats,
Zak pseudo-rooms and save profiles. These need individual classification before
further removal; sharing these V2 paths does not establish complete V3 support.
Gameplay validation of walking, room changes and music is still outstanding.

## Pinned reference entry points

- [Script execution](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/script.cpp): `runAllScripts`, `executeScript`, `runScriptNested`, `freezeScripts`, `decreaseScriptDelay`.
- [V2 opcodes](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/script_v2.cpp): `o2_delay`, `o2_startScript`, `o2_chainScript`, `o2_actorOps`.
- [Variable delays](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/script_v5.cpp): `o5_delayVariable`, inherited by V2.
- [Actors](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/actor.cpp): `Actor_v2::walkActor`, `Actor_v2::remapDirection`, `Actor_v2::isPlayer`, `Actor_v3::calcMovementFactor`.
- [Classic costumes](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/costume.cpp): `costumeDecodeData`, `increaseAnim`, `loadCostume`.
- [Rooms](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/room.cpp): `startScene`.
- [Game/version profiles](https://github.com/scummvm/scummvm/blob/b48a7e9c3f3f1760fe0a56ebcdf211d9b88ca51b/engines/scumm/detection_tables.h): Maniac V1/V2, Zak V1/V2 and Zak FM-Towns V3.
