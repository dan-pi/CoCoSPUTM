# VBCC port: where it stands (branch vbcc-port)

## Toolchain
- VBCC's 6809 code generator is the `hc12` backend with `-cpu=6809` (machines/hc12/machine.c,
  `CPU==6809`): `make TARGET=hc12` in vbcc/ gives `bin/vbcchc12`. Source: github.com/asig/vbcc
  (a mirror of compilers.de's vbcc, vasm and vlink; no 6809 runtime library or target config).
- vasm: `make CPU=6809 SYNTAX=std` gives `vasm6809_std` (VBCC's output is its std syntax);
  needs `-opt-branch` for long branches. vlink builds as is.
- The release has the runtime (libvc.a) for Vectrex, OS-9 and sim6809 only; a CoCo target
  (config, linker script, the libc pieces the engine uses) is still to be made.

## Size trial (tools/coco3/vbcc_size_trial.py), Zak, code section only
Compiler: the vbcc6809 release of 2026-01-25 (vbcc6809_20260125.zip: compiler, vasm, vlink,
libc sources for Vectrex/OS-9/sim6809; ABI: first 16-bit argument in D, the rest on the stack,
return in D/X, Y callee-save; CMOC passes everything on the stack).

| file | CMOC 0.1.101 | VBCC -O=3 -size | VBCC -O=1 -size |
|---|---|---|---|
| walk_box.c | 1784 | 2276 (+27%) | 2118 (+18%) |
| actor.c | 7153 | 7033 (-2%) | 6535 (-9%) |
| inventory.c | 801 | 907 (+13%) | 862 (+7%) |
| ui_strings.c | 434 | 372 (-15%) | 413 (-5%) |
| vm.c | 11226 | 10637 (-6%) | 10170 (-10%) |
| heap_coco.c | 545 | 536 (-2%) | 561 (+2%) |
| total | 21943 | 21761 (-1%) | 20659 (-6%) |

`-O=-1` (all passes) is smaller still on the files it compiles (about -13%) but the compiler
segfaults on vm.c with it (also with -no-peephole or -speed). The runtime helper calls
(__mulint16, __divint32, __lsll ...) are unresolved here and would add to VBCC's side.
So against CMOC 0.1.101, VBCC is about even to 6% smaller: the large gain over CMOC 0.1.86
came from upgrading CMOC, not from changing compiler.

## Blockers found so far
- `vm.c`: the compiler segfaults with -O=-1 (after "suspicious loop" in reset_game_state); -O=3 and -O=1 work.
- `resource.c`, `script.c`: "redeclaration with new storage-class" (static forward declarations
  VBCC reads differently): source changes.
- `#pragma once` is ignored by VBCC's preprocessor: headers need include guards (or gcc -E first).
- No `asm { }` blocks: the C files with inline assembly (diskio_coco.c, engine_bank.c, ...) need
  their asm moved to .asm files.
- The calling convention differs from CMOC's: every hand-written .asm file that calls or is called
  from C (about 40) and banklink.py's thunks (they read CMOC's assembly output) need reworking, and
  the assembler is vasm (std syntax) instead of lwasm.
