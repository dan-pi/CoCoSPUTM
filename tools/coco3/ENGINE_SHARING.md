# Shared Zak / Maniac Mansion engine

Both CoCo games build from `src/`: `GAME=zak` defines `GAME_ZAK`, and
`GAME=mm` defines `GAME_MM`. The original file merge still contained two
copies of 73 function definitions. Those functions now each have one
definition, with common control flow and declarations written once.

The shared implementation covers VM setup and frame processing, actor
walking/drawing, script execution and common opcode handlers, inventory,
resource allocation/loading, state structures and error declarations.
`CEL_LEVELS` describes the 16 costume levels for both games.

## Retained compatibility differences

This consolidation preserves the behaviour at `adbddc4b`; it does not
choose new behaviour where the inherited engines differ.

| Area | Difference retained in the shared code |
| --- | --- |
| Actors and costumes | Actor counts, MM palette indices and command pointers versus Zak command offsets, animation and walking conventions |
| Script scheduling | MM's ordered slot/parent bookkeeping versus Zak's slot scan and reuse flags |
| Opcodes | Different supported entries, operand handling and game-specific commands |
| VM and saves | Existing field types/order, scheduler state, save identifiers and serialized fields |
| Resources | Sound numbering/preload policy and MM's script-167 patch |
| Interface and rooms | Existing palette, room, language, input, fade and timing differences |

Keep common fixes in the shared body. Put format/compatibility differences
at the relevant operation rather than copying the whole function. Avoid
reordering serialized state or importing the other game's scheduler as
incidental cleanup. A future behavioural unification needs its own
evidence; byte-identical consolidation cannot establish that such a change
is correct.

## Verification without an emulator

This records the sharing-only refactor at `54da9437`. The later compiler-warning
cleanup changes generated code and has its own build record in BUILD_PLAN.md.

The baseline and consolidated engines were built with CMOC 0.1.86 and
LWTOOLS 4.25, for both games with default audio and with the real C64-derived
xSID drivers. All four resulting `engine.bin` files match their respective
baseline byte for byte, including the integrated PCjr player. Link-map
checks pass. This establishes no added code/data cost or executable change
for those configurations; it is not a gameplay or listening test.

An additional comparison checked 48 preprocessed C token streams: the six
changed engine C files, both games, script/heap debug off/on and xSID/SSC
flags off/on. Only generated `map_auto_cs_*` / `map_auto_ds_*` local names
were normalised, since their suffix uses `__LINE__`. The rest of each token
stream matched. No original game resources were added to the repository.

The seven optimiser tests and three memory-map tests pass:

```sh
python3 -m unittest discover -s tests/coco3 -p 'test*optimizer.py'
python3 -m unittest discover -s tests/coco3 -p test_engine_map.py
```

Use separate build directories for baseline/refactored and flag variants.
For a future sharing refactor, compare the linked engine binaries as well
as checking maps. Compiler warnings were addressed in the follow-up cleanup;
gameplay validation of the earlier camera/dialog/sound changes remains open. The V3
branch must be reconciled with this common engine before integration.

## Equivalent compatibility branches

The follow-up shares the locked/pickupable class-test helper, inventory-first
object-header lookup, script-running predicate, actor-presence predicate,
stop/turn animation dispatch, fixed sentence-variable reads and inventory
highlight style selection. Redundant game-specific declarations and variable
macros are removed as well.

Actor presence returns a canonical boolean; all current callers use it as a
condition. Script-running queries retain each game's existing search policy:
MM searches its ordered slot table, while Zak searches occupied slots. This
change does not merge schedulers, alter opcode entries, timer expiration,
walking arithmetic, costume data or serialized save fields.

`test_shared_compat.py` compiles the actual helper bodies as native host C for
both games. It checks all class bytes, both jump senses and signed-offset
extremes; operand-read order; all byte-valued actor local IDs; inventory/room
lookup priority; and script matches across slots, states, types and table
membership. These tests use stubs at resource/mapping boundaries and do not
validate MMU behaviour or full gameplay.

All six default/xSID/SSC build combinations remain warning-free with map
checks and packaged images. Relative to the warning-cleanup baseline, linked
code totals shrink by 54 bytes for Zak and 35 for MM using CMOC 0.1.86 and
LWTOOLS 4.25. Bank 4 is unchanged, including its 7-byte xSID margin.

```sh
python3 -m unittest discover -s tests/coco3 -p test_shared_compat.py
```
