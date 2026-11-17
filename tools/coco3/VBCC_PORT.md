# VBCC port: where it stands (branch vbcc-port)

## Toolchain
- VBCC's 6809 code generator is the `hc12` backend with `-cpu=6809` (machines/hc12/machine.c,
  `CPU==6809`): `make TARGET=hc12` in vbcc/ gives `bin/vbcchc12`. Source: github.com/asig/vbcc
  (a mirror of compilers.de's vbcc, vasm and vlink; no 6809 runtime library or target config).
- vasm: `make CPU=6809 SYNTAX=std` gives `vasm6809_std` (VBCC's output is its std syntax);
  needs `-opt-branch` for long branches. vlink builds as is.
- No 6809 runtime library (`__divint32`, `__lsll`, `__mulint16` ... ) and no CoCo target: to be
  written (the author's vbcc6809_20260125.zip has the Vectrex/Dragon ones; compilers.de is not
  reachable from the workspace).

## Size trial (tools/coco3/vbcc_size_trial.py), Zak, `-O=-1 -size`, code section only
| file | CMOC 0.1.101 | VBCC |
|---|---|---|
| walk_box.c | 1784 | 1988 (+11%) |
| actor.c | 7153 | 6141 (-15%) |
| inventory.c | 801 | 676 (-16%) |
| ui_strings.c | 434 | 237 (-46%) |

Runtime helper calls are unresolved (they would add), so the real gain is smaller.

## Blockers found so far
- `vm.c`: VBCC writes an empty .s (no error) after "suspicious loop" in reset_game_state.
- `resource.c`, `script.c`: "redeclaration with new storage-class" (static forward declarations
  VBCC reads differently): source changes.
- `#pragma once` is ignored by VBCC's preprocessor: headers need include guards (or gcc -E first).
- No `asm { }` blocks: the C files with inline assembly (diskio_coco.c, engine_bank.c, ...) need
  their asm moved to .asm files.
- The calling convention differs from CMOC's: every hand-written .asm file that calls or is called
  from C (about 40) and banklink.py's thunks (they read CMOC's assembly output) need reworking, and
  the assembler is vasm (std syntax) instead of lwasm.
