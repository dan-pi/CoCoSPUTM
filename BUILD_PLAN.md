# CoCoSPUTM Porting Plan

Original: 14 November 2026 · @Dan. Reconciled: 15 November 2026.

[Build instructions](BUILD.md). This incorporates the supplied Claude plan and repository changes through `6b63e5d`. Historical MAME results are retained; no emulator was run for this documentation update. Planned capabilities below are distinguished from current implementation.

## Overview

- Goal: Port MEGASPUTM, kibo's GPL-3 SCUMM v2 interpreter for the MEGA65, to the Tandy Color Computer 3 (CoCo 3) with 512K RAM, supporting the English Amiga versions of Zak McKracken and Maniac Mansion.
- The port uses the player's own original game disks. No copyrighted game data is distributed.

## Where it stands (28 December 2026)

Everything below has run only in the project's own emulators, on the 6809 paths; none of the current builds has been on a real CoCo 3. Where this section and the older ones below differ, this one is current.

| Game | Played by a script |
| --- | --- |
| Passport to Adventure | its three demos to their ends; Monkey Island in German too |
| Loom | from the title to "The End", by one route (Standard mode) |
| Indiana Jones and the Last Crusade | plays to the end (by script; the zeppelin and the other ways through the castle not tried) |
| The Secret of Monkey Island | from switching on, through the three trials, the crew, Stan and the voyage, Monkey Island, the ghost ship and the church, to the end and its credits. The beach there takes about 7 seconds to appear, disks not counted All 94 places open without an engine error |
| Maniac Mansion | from switching on to "You won the game!", with Dave, Bernard and Razor, by the Meteor Police; the other kids and endings not tried |
| Zak McKracken | from switching on to "THE END", by one route: Seattle, Nepal, Zaire, Mexico, Peru, Stonehenge, Egypt, Bermuda and Mars, with all four people. The lottery and the other ways through not tried |

How: [PLAYTESTING.md](PLAYTESTING.md).

Next, in order: the disks on a real CoCo 3 with real sound cartridges; frame rate and room loading.

## Feature completeness against ScummVM (28 December 2026)

Games: Zak McKracken and Maniac Mansion (SCUMM v2), Loom and Indiana Jones and the Last Crusade (v3), Monkey Island and the Passport to Adventure sampler (v4). The v3 and v4 games read their own files from the disks unchanged.

All look for a Games Master Cartridge by default (`GMC=1`): its SN76489 is preferred over the Sound Cartridge's AY for PCjr sound.

The script opcodes, script scheduling, room entry and exit, verbs, inventory, dialogue, saved games and limits have been compared with ScummVM and the differences found fixed. Added last: screen shake (Loom, Indy 3), Loom's second button as a click, "." to skip a line of speech in Zak and Maniac Mansion, and Indy 3's "i" key.

Still different:
- Loom and Indy 3 are silent without a sound card or cartridge (MT-32, OPL/OPLL, GMC or SSC). This is by design: there is no sound through the CoCo's 6-bit DAC, which costs too much speed.
- Indy 3's series IQ is written at IQ saves and loads, not after every points award as ScummVM does: that would ask for the save disk in the middle of play. "i" shows the series total as of the last IQ save or load, and never less than the episode's.
- Zak and Maniac Mansion use our own 8x8 font (the v3 and v4 games their own); drawBox keeps 4 boxes on the picture (those below it are drawn straight to the screen); 20 script slots (ScummVM 80), 10 actors (13), nesting 12 (15); object renames are kept and saved (12 names in Indy 3, 8 in Loom, 32 in Zak and Maniac Mansion, all of Monkey Island's).
- The room-change effects the games' scripts ask for match ScummVM. Pixel drawing (masking, costume decoding, scaling) has not been compared.
- While the screen shakes, 8 fewer lines are shown (Loom 25 fewer).

Not proven:
- Other routes and endings than those above.
- Anything on hardware: drives (the 6 ms head step above all), sound cartridges, the 6309 paths of the latest changes.
- Indy 3's save screen has not been tried, sound needs listening to, and some tests in `tests/coco3/` fail.

Speed: see the README. Room left in the code banks: `make` prints it for each build; anything new in Loom, Indy 3 or the sampler usually needs room made first.

## Project decisions

| Item | Decision |
| --- | --- |
| Target | CoCo 3, 512K RAM minimum |
| CPU | MC6809, with optional HD6309 native-mode optimisations |
| Compiler | CMOC |
| Assembler/linker | lwtools |
| Distribution | JVC-format floppy images, 80-track double-sided by default; 40-track supported |
| Fork | dan-pi/sputm-coco |
| Upstream | kibo/megasputm |
| Games | English Amiga Zak McKracken and Maniac Mansion |
| Operating system | Direct hardware execution, no OS-9 (boots via `DOS`; see [TECHNICAL.md](TECHNICAL.md#why-no-os-9-and-what-that-means-for-hard-disks)) |
| Licence | GPL-3, retaining upstream COPYRIGHT files |

- The fork is a snapshot of upstream main at 12e1ad5 (27 September 2026), imported as f9e1694. It diverges from upstream.
- Maniac Mansion support comes from upstream's 1.x-mm branch (c80a72f). One source tree builds either game using GAME=zak or GAME=mm.


## Current status

The following milestone summary includes historical results. PCjr/GMC/SSC playback and shared-engine work have since landed; the detailed M9 and shared-engine sections supersede earlier roadmap language.

Implemented milestones:
- M0: CoCo 3 boot, GIME video, banking and vsync.
- M1: Amiga game-data extraction and conversion for both games.
- M2: MMU mapping, keyboard, joystick, mouse and timer.
- M3: Raw-sector disk loader and game-disk packing.
- M4: Room decoding and rendering.
- M5: Engine logic and introductory sequences.
- M6: Software actors and double buffering.
- M9: Sound effects implemented; cartridge music architecture defined and demonstrations in progress.
In progress:
- M8 (performance optimisation) is largely done; see M8 below.
- M7 (playable game) is in playtesting. A playable build of both games exists and is being playtested. Neither game has been played through to the end yet.

## Source and hardware review

- The engine contains approximately 20,000 lines of C and assembly. Its separate MEGA65 setup utility contains approximately 17,000 lines.
- The game logic is largely portable C. The main porting work involves graphics, memory mapping, disk I/O, interrupts and audio.
- The MEGA65 uses a 45GS02 at 40.5 MHz, hardware DMA, VIC-IV graphics and 8 MB of additional RAM. The CoCo 3 provides a 6809 at 1.79 MHz, GIME graphics, an 8K-page MMU and 512K RAM.
- The existing MEGA65 memory architecture uses 8K banking windows. This maps naturally onto the CoCo 3 MMU.

## Main hardware replacements

| MEGA65 feature | CoCo 3 replacement |
| --- | --- |
| 45GS02 CPU | 6809, optional HD6309 native mode |
| MAP banking | GIME MMU, 8K blocks |
| 8 MB attic RAM | Expanded resource cache |
| DMA | 6809/6309 assembly block copies |
| VIC-IV graphics | GIME 320×200, 16-colour bitmap |
| RRB layers | Software sprites and masking |
| Hardware sprites | Software cursor |
| Hardware palettes | GIME palette and software remapping |
| Raster interrupt | GIME 60 Hz vsync interrupt |
| FDC/D81 | WD1793-family controller and raw-sector loader |
| Audio DMA | Supported sound cartridges |
| CIA input | CoCo keyboard, joystick and analog mouse |
| Hardware arithmetic | 6809 MUL and assembly helpers |
- The platform tick and rendered update rate differ. A 60 Hz logical tick does not establish 60 FPS; frame-driven animation and scripts can still be delayed by expensive work.
- The EGA palette maps to the CoCo's 64-colour RGB space. Composite output requires a separate approximation table.
- An original 8×8 font is included, generated from Daniel Hepper's public-domain font8x8.

## Compiler and module architecture

The original source uses Calypsi-specific extensions that CMOC does not support:
- 110 __auto_type declarations.
- 146 __far / __huge pointers.
- 83 #pragma clang section directives.
- 28 zero-page attributes.
- Inline 45GS02 assembly and compiler-specific interrupt/task attributes.
These are replaced with explicit types, block-and-offset resource handles, separately linked modules and small assembly stubs. A thin src/platform/coco3/ layer isolates CoCo-specific memory, graphics, disk, input, timer and audio functionality.

## Module decisions

| Module | Treatment |
| --- | --- |
| script.c, walk_box.c, inventory.c, index.c, ui_strings.c | Retain |
| vm.c | Adapt banking and hardware access |
| actor.c | Retain logic, replace rendering |
| resource.c | Adapt to MMU-backed resource heap |
| charset.c | Replace character font |
| gfx.c, gfxmem.c | Rewrite for GIME bitmap graphics |
| diskio.c | Rewrite for raw-sector floppy access |
| map.s, map.c, init.s, init.c, main.c | Rewrite |
| irq.c | Rewrite for GIME vsync |
| input.c | Rewrite for CoCo input |
| util.c, dma.c, hyppo.c | Replace or remove |
| sound_mod.c, vm68k.c | Remove Amiga 68000 audio emulation |
| sound_sid.c | Adapt for CoCo xSID hardware |
| src/setup/ | Replace with PC-side Python tools |
The original function names are retained where practical to make upstream debugging easier.

## Memory architecture

The CoCo 3's 512K provides 64 physical MMU blocks of 8K. The engine uses eight CPU address slots:
| Slot | Address | Purpose |
| --- | --- | --- |
| 0 | $0000–$1FFF | Stack (below $0600), low code (room drawing, floppy, font), low data |
| 1–2 | $2000–$5FFF | Code banks: five 16K banks (0–4), plus optional xSID bank 5, one mapped at a time |
| 3 | $6000–$7FFF | Fixed code: C runtime, interrupt handling, platform, bank thunks |
| 4–6 | $8000–$DFFF | Data window (24K): a resource, the near data, or a drawing routine's blocks |
| 7 | $E000–$FDFF | VM state and globals ($FE00 up: vectors and I/O) |
- A mapped resource always shows at least its first 16K in the 24K data window.
- The initial memory allocation was revised during implementation to accommodate double buffering, room decoding, object caches and sound.

## Current memory improvements

- Screens use 7 blocks each (51,200 bytes): 256-byte rows, the GIME's 512-pixel virtual line, for hardware scrolling.
- Room backgrounds use 8 blocks (up to 960 pixels); the room mask uses 2.
- The composite (background with objects) is a ring of 48 strips in 3 blocks; the view mask sits in screen A's last block.
- Actor images use 2 blocks.
- The resource heap is 64K; inventory objects have their own 16K heap.
- The resource cache has a nominal 92 KiB without xSID or 76 KiB with xSID, including reusable sound pages and block tails; active sound reservations reduce availability.
- Graphics variables live in bank 3; startup/allocator code lives in bank 4; disk I/O BSS uses always-mapped low RAM. Link-map checks enforce section bounds. Earlier free-space figures predate the engine merge and PCjr additions and must be remeasured.
- The engine detects RAM past 512K at start-up (1MB or 2MB expansions whose MMU takes block numbers past $3F) and uses all of it as resource cache, up to 1.5MB more. Checked in MAME with -ramsize 2M.
- Disk BASIC is no longer needed after the boot loader transfers control to the engine.

## Data pipeline

A PC-side Python tool (tools/coco3/mkgamedisks.py) turns the player's own Amiga .adf disks into ready-to-boot CoCo .dsk images; nothing from the original game ships with the port.
1.  Extract. Read the Amiga OFS file system on both .adf images and extract 00.LFL–59.LFL. This ports the logic of src/setup/adf.c.
2.  Verify. Check each file's size and checksum against the per-language tables in src/setup/mmsetup_core.c (English only for this port).
3.  De-obfuscate. The LFL bytes are stored XOR 0xFF. Undo this on the PC rather than on the 6809.
4.  Strip or retain. Extraction strips Amiga sounds by default; use `--keep-sounds` for audio-enabled builds. Sound effects and music are converted separately by the sound pipeline.
5.  Pre-convert. Where useful, re-encode resource data into layouts better suited to the 6809 renderer and resource loader.
6.  Compress. Park this item: Compress individual resources on disk using a lightweight format with a small, fast 6809 decompressor. Decompress resources into their normal working representation in RAM. There is no requirement to retain compressed data in memory. Compression must be evaluated against both disk-space savings and decompression time; avoid formats requiring excessive CPU time or large decompression buffers.
7.  Pack. Write a boot disk (engine, font, index) and data disks with a custom directory. The current directory records length, disk location and checksum. Compression remains parked; add compressed/uncompressed lengths if implemented. Build the final .dsk images, plus a pre-formatted blank save disk image matching the selected track geometry.
- Compression is a storage optimisation, not a runtime memory optimisation. The resource heap and cache hold decompressed resources so that drawing and script execution do not repeatedly pay the decompression cost.
- Planned compression reporting: actual compressed vs. uncompressed sizes, per-resource-type savings, resulting disk counts, and remaining free sectors for both 80-track and 40-track double-sided formats.

## Initial uncompressed data sizes

| Game | Original data | Without Amiga sounds |
| --- | --- | --- |
| Zak McKracken | 1,403,661 bytes | 883,679 bytes |
| Maniac Mansion | 829,339 bytes | 554,010 bytes |

## Disk formats and multi-drive behaviour

The default is 80-track double-sided floppy images.
| Format | Capacity | Zak, with sounds | Maniac Mansion, with sounds |
| --- | --- | --- | --- |
| 40-track DS | 360 KB | 5 | 3 |
| 80-track DS | 720 KB | 3 | 2 |
- 40-track images remain supported through DISK_TRACKS=40.
- The JVC disk format uses 18 sectors per track and two sides. The boot disk contains a small Disk BASIC filesystem; game data is accessed directly through the raw-sector loader.
- The disk packer places the opening sequence first on disk 1, shares costumes and scripts across disks, and groups rooms according to walking order. This minimises disk swaps during normal gameplay.
- Multi-drive & CoCoSDC support: When a resource is requested on another disk, diskio.c probes Drive 1 before prompting the user to swap disks in Drive 0. On dual-drive systems or a CoCoSDC with two mounted images, Maniac Mansion runs without disk swaps and Zak McKracken swaps are halved.

## CPU support and optimisation

One build supports both the MC6809 and Hitachi HD6309. At startup, the engine detects the CPU. On a 6309 it enables native mode and uses:
- TFM block transfers.
- 32-bit register operations.
- Optimised room decoding.
- Faster strip, mask and screen copies.
On a 6809, the standard assembly paths are used. CMOC generates 6809 code on both processors; only hand-written assembly takes advantage of the 6309. Floppy transfers temporarily return to 6809 emulation mode because the HALT-synchronised transfer routine is cycle-timed for that processor.

## Historical MAME measurements

| Test | CoCo 3 / 6809 | CoCo 3 / 6309 |
| --- | --- | --- |
| Room slideshow | 615 seconds | 483 seconds |
| Zak intro | Baseline | Approximately 15% faster |
Both paths produce matching room images.

## Milestones

Both games are developed together, with one source tree and separate game builds.

## M0 – Toolchain skeleton

Status: Done
- CMOC and lwtools produce a bootable CoCo 3 program.
- GIME graphics, colour bars, banked module execution and the 60 Hz vsync interrupt are working.

## M1 – Data converter

Status: Done
- Python converter extracts and verifies all game resources.
  - Zak: 60 files verified.
  - Maniac Mansion: 56 files verified.
- Both games have their own data profiles and disk layouts.

## M2 – Platform layer

Status: Implemented
- MMU mapping helpers, GIME vsync interrupt, and 60 Hz timer (with 50 Hz PAL GIME detection/scaling).
- Keyboard, joystick and mouse input.
- Software cursor.
- CMOC compatibility work.

## M3 – Disk and resources

Status: Disk loader implemented
- Raw-sector floppy loader, disk directories, Drive 0/1 checks, and disk-swap prompts are working.
- MAME verifies every room checksum for both games, including disk swaps.
- Measured loading times: Maniac Mansion: 87 seconds; Zak McKracken: 124 seconds.

## M4 – Room rendering

Status: Done
- The 6809 assembly renderer handles column RLE background decoding, room masks, object images, 4bpp GIME graphics, horizontal scrolling, and 8×8 text.
- A Python reference renderer (roomgfx.py) verifies the assembly output. All 59 Zak rooms and 53 Maniac Mansion rooms match the reference byte for byte.

## M5 – VM and scripts

Status: Done
- The engine's VM and script logic compile under CMOC.
- The bank linker places engine code into fixed code and five 16K banks (0–4), plus optional xSID bank 5, with generated cross-bank call thunks.
- In MAME: Zak runs through the Lucasfilm logo, title, dream and credits to his apartment; Maniac Mansion runs through kid selection and its intro to the sidewalk.

## M6 – Actors

Status: Done
- Software actor rendering includes costume cel decoding, mirroring, palette remapping, room and object masking, save-under handling, and double buffering with vsync screen flipping.
- Both games display their actors correctly in the introductory sequences. Actor drawing is a significant performance cost and is part of M8 optimisation.

## M7 – Playable game

Status: In progress
- Implemented: Software cursor, save and load using dedicated save disks (fourteen save slots), Zak's flashlight window, inventory object heap, verb display, room transitions and colour changes, and help screen.
- Verified: Every resource loads from every disk, including the shared copies on each disk (Zak 744, Maniac Mansion 505, none bad).
- Remaining work:
  - Complete full playthroughs of both games (covering multi-kid camera pans and meltdown timer in Maniac Mansion; multi-planet inventory transfers and possession puzzles in Zak).
  - Fix any gameplay issues discovered during testing.
  - Confirm saving and loading on both 80-track and 40-track save disks.
  - Validate the implemented interruptible drawing and MMU-safe IRQ restoration during heavy drawing (tracked under M8).

## M8 – Performance optimisation

Status: Largely done
Historical profiling informed the work below. Recent optimisations used static checks and compile-only builds. Historical updates/s and percentage figures below are not measurements of the latest code.
| Area | Done | Result |
| --- | --- | --- |
| Scrolling | GIME hardware scrolling; only strips coming into view are copied | A scroll step no longer copies the whole play area (about 150 ms per screen on a 6809) |
| Screen copies | Composite ring; unchanged objects not decoded again | Only new strips and changed objects are copied |
| Actor rendering | Unchanged actors keep their image and aren't redrawn on screen | Maniac Mansion sidewalk walk: 10.2 updates/s, up from 4.4 |
| Dirty rectangles | Changed areas tracked in room coordinates across scrolls | Survive scrolling |
| Room decoding | Four-row merge, faster copy runs | About 7% faster |
| Memory/cache | 92 KiB / 76 KiB nominal cache (without / with xSID), less active sound reservations; expansion cache | Fewer disk reads on revisits |
- The GIME's 512-pixel virtual line (HVEN) is used for hardware scrolling. Rooms up to 512 pixels wide scroll within a screen window; wider rooms move the window and require a redraw at its edge.
- Current `profile.py` baseline (300 frames in `fastsim`):
  - **Maniac Mansion (`mm`, `stage-0.sav`):** 15.0 updates/s idle (72.0% idle in `_irq_wait_for_jiffy_timer`); 11.0 updates/s walking (40.3% idle; `actor_asm` 26%, `actor` 11%).
  - **Zak McKracken (`zak`, `stage-0.sav`, room 20):** 9.8 updates/s (`vm` 49%, `actor_asm` 10%, `gfx_coco` 8%).
  - **Indiana Jones and the Last Crusade (`indy3`, `stage-0.sav`, room 12):** 20.3% idle in `_irq_wait_for_jiffy_timer` (`actor_asm` 20%, `gfx_coco` 8%, `actor` 7%, `vm` 6%).
  - **The Secret of Monkey Island (`monkey`, `stage-0.sav`, room 12):** 0% idle (`native_img` 23%, `actor_scale` 18% with `column` at 16.5%, `comp_rows` 14%). All three hotspots are already hand-written 6809 assembly (`column()` in `actor_scale.c` is inline 6809 assembly in `--low-code`, where `$0600–$2000` is full and cannot fit unrolled loops without relocating low-code/BSS).
  - **CPU optimisation conclusion:** CPU optimisation is complete across v2–v4; remaining M8 work is hardware/playback validation rather than further cycle-tuning.
- Still open (M8):
  - Audio continuity: interruptible drawing and exact MMU restoration around the IRQ frame hook are implemented. Playback has not verified the stutter fix. Audit any remaining interrupt-masked paths, including cache copies and stack-based blits; the following windowing/chunking ideas remain conditional proposals.
    - Safe IRQ Windowing: Keep the 60 Hz vsync ISR self-contained inside fixed Slot 3 ($6000–$7FFF) and Slot 7 ($E000–$FDFF), saving and restoring any temporary MMU mappings it touches so standard blitters can run with IRQs enabled.
    - Strip-Chunked Blitting: For fast assembly routines that hijack the S stack pointer (PULS/PSHU block copies) and must disable IRQs, break rendering into 16- or 32-scanline strips and briefly unmask IRQs (or poll the GIME IRQENR vsync flag) between strips to service the audio driver.
    - FDC Disk Loads: Raw WD1793 sector transfers must keep interrupts disabled to avoid losing NMI/HALT-timed bytes; music cleanly mutes or pauses during floppy reads and resumes immediately afterward.
  - Progressive room decode: cooperative background and mask slices are implemented, with cursor service between slices and sound interrupts left enabled. Hardware validation remains open; this does not claim faster decoding or a hard per-frame time limit. See [progressive room decoding](tools/coco3/PROGRESSIVE_ROOMS.md).

## M9 – Sound

Status: xSID translation, PCjr playback on GMC/SSC and FM+ support are implemented. Recent playback and hardware-selection behaviour still require validation.

## Sound architecture

Four music configurations are described below. The listed order is the target policy; current code can select GMC PCjr resources before the SID path when both are present. Resource availability also affects selection.
1.  CoCo xSID Multi-Pak interface (preferred)
  - Native 6581/8580 SID music and sound effects.
  - Resources extracted from the original English C64 versions of Zak McKracken and Maniac Mansion and adapted for CoCo xSID playback.
2.  IBM PCjr/Tandy sound via Games Master Cartridge (GMC)
  - Music and sound effects sourced from the original DOS PCjr/Tandy versions.
  - Direct playback through the GMC's SN76489 PSG at $FF41 (no pitch/register translation required).
3.  IBM PCjr/Tandy sound via Tandy Speech/Sound Cartridge (SSC)
  - Music and sound effects sourced from the original DOS PCjr/Tandy versions.
  - Playback through the SSC's AY-3-8913 PSG. 
  - Convert on the fly from SN76489.
  - Conversion pipeline: Backlog - PC-side Python tools pre-scale PCjr/Tandy 10-bit frequencies and 4-bit attenuation tables into compact AY-3-8913 register frames (handling the 4th-channel noise-to-tone mixing priority offline), with a target runtime budget to measure; no sub-0.5% CPU result is established. The current implementation converts PCjr resources as they play, rather than using this proposed offline pipeline.
4.  SuperSprite FM+ (fallback)
  - Music playback through its YM2413 FM synthesiser.
  - Uses the existing Amiga-derived FM music conversion (fmmusic.py).
  - Automatically selected when no xSID, GMC, or SSC hardware is detected.

## Hardware detection and selection

Target hardware-selection requirements (validate slot safety and priority on hardware):
- Preserve and restore the Multi-Pak Interface (MPI) slot register ($FF7F) around non-disk slot probes, skipping the active FDC/CoCoSDC slot.
- Check for xSID first; if absent, check for GMC (SN76489), then SSC (AY-3-8913), and finally SuperSprite FM+.
- v3 games (native mode): MT-32 on a MIDI Maestro first (Loom), then an OPL2/OPL3 on the Multi-Pak (`$FF50`/`$FF51`, AdLib timer test; never run on a card). A MEGAmini's built-in YMF262 is looked for in its "virtual slot" 5 (`$FF7F` low nibble `0100`), selected around each write, with its audio sent to the cartridge port (`$FF42`, virtual slot 16); taken from its manual, not tried on one, and skipped if the floppy controller is in slot 1, then the SuperSprite FM+ (YM2413).
- If no supported music hardware is present, run silent.
- Sound effects use the selected PSG/SID hardware where supported.

## Testing

- Verify safe hardware detection, slot restoration, initialisation, playback, and fallback selection on both MAME and real CoCo 3 hardware (with and without a Multi-Pak Interface).
- Verify clean audio pause/resume across floppy disk reads and disk-swap prompts.
- v3 sound is checked without an emulator by `tests/coco3/test_adlib_native.py` (the OPLL driver's on-CoCo conversion against `adlibsound.convert`, 300 random resources per game, including 8K block crossings, replay and rejection of non-music) and `tests/coco3/test_opl_native.py` (the OPL driver against the OPLL one: same keyed voices and drums tick by tick, only OPL registers written), both run by `tests/coco3/sim6809.py`, a minimal 6809 interpreter (a test tool, not a machine emulator). Build the drivers first: `make -f Makefile.coco3 GAME=loom|indy3|monkey BUILD=<dir> v3drivers`. `make -f Makefile.coco3 v2check` must report zak and mm unchanged.
- Music and sound effects are subject to human listening and playtesting. No automated comparison or subjective ranking of different sound-generation methods is required.

## Side projects: PCjr/Tandy Audio Demos – Indiana Jones, Monkey Island and Loom

Investigate three standalone CoCo 3 audio demos using the original DOS/EGA versions of:
1.  Indiana Jones and the Last Crusade: The Graphic Adventure
2.  The Secret of Monkey Island
3.  Loom (note: standard 1990 EGA floppy Loom shipped with AdLib, CMS/Game Blaster, MT-32, and PC Speaker drivers rather than native Tandy 3-voice music; investigate either CMS/AdLib-to-AY reduction or fan Tandy patches)

## Scope and constraints

- Scope: Obtain original DOS game data; extract music sequences, sound effects and instrument definitions; study original drivers and timing; extend the Python converter to produce AY-3-8913 register streams; build standalone CoCo 3 demo disk images tested via the Tandy Speech/Sound Cartridge (with optional SN76489 output for the GMC).
- Constraints: Independent audio research projects outside the CoCoSPUTM engine (Indiana Jones and Loom require SCUMM v3; Monkey Island uses a later SCUMM version). Reuse the existing PCjr/Tandy-to-AY conversion pipeline wherever practical and stay within the 60 Hz CPU budget.
- Deliverables: Three standalone CoCo 3 audio demos and reusable Python extraction/conversion tools.

## CoCo 3 Hardware Auto-Detection & Enhancements

CPU detection, PAL/NTSC handling, expansion RAM, other-drive checks and RGB/composite switching exist in the platform code. Claims of swap elimination, exact timing and hardware safety below are validation targets, not new test results.

The platform supports the following detection/adaptation paths; exact timing, hardware combinations and claimed swap reductions need validation:
- CPU Mode (MC6809 vs. HD6309): Detects a Hitachi HD6309 and enables native mode (MD register) for TFM block transfers, 32-bit W/Q arithmetic, and faster room/sprite blits, automatically dropping back to 6809 emulation timing during HALT-synchronised floppy transfers.
- NTSC vs. PAL Video Timing (60 Hz vs. 50 Hz): Measures GIME vertical sync rate against the colourburst/timer clock at boot. On 50 Hz PAL CoCo 3 machines, it applies a 6:5 tick accumulator so game logic, cutscenes, and music playback run at true 60 Hz speed instead of running ~17% slow.
- Expanded RAM Detection (512K up to 2 MB): Probes MMU blocks above $3F (up to $FF) to detect 1 MB or 2 MB upgrades (such as Triad or Boone expansions) and automatically claims all extra banks for the decompressed resource cache, eliminating most mid-game floppy reads.
- Multi-Drive & CoCoSDC Awareness: Checks Drive 1 before prompting for a disk swap on Drive 0, allowing dual-drive setups or CoCoSDC dual-image mounts to run Maniac Mansion swap-free and halve swaps in Zak McKracken.
- RGB vs. Composite Palette Switching: Supports instant toggling between the crisp 64-colour RGB palette and a perceptual composite-approximated palette (plus artifact-safe UI text contrast) for composite/RF monitors.
- Non-Destructive Sound Hardware Probe: Preserves Multi-Pak Interface slot selection ($FF7F) and skips active FDC/CoCoSDC slots while probing for xSID → GMC (SN76489) → SSC (AY-3-8913) → SuperSprite FM+, staying silent without one.

## Build and development tools

| Tool | Purpose |
| --- | --- |
| CMOC | 6809 C compiler |
| lwtools | 6809 assembler and linker |
| Python 3 | Game converter and disk packer |
| MAME | CoCo 3 and HD6309 testing |
| XRoar / VCC | Additional CoCo emulation |
| Headless harness | Automated 6809 testing |
| Calypsi | Optional upstream comparison |

## Build commands

- Main build: make -f Makefile.coco3
- Automated tests: make -f Makefile.coco3 test
- Clean build: make -f Makefile.coco3 clean

## Important build options

- `XSID=1`: enable xSID (default 0); use `C64DISKS` and Zak `C64BOOT` for real drivers. `XSID_BASE=0xFF40`, `XSID_SLOT=0` are defaults.
- `PCJRDIR=path`: source PCjr resources from the user’s DOS game directory for GMC/SSC playback. There is no `GMC_MUSIC` Makefile option.
- `SSC_MUSIC=1`: include Amiga-derived AY music streams (default 0). PCjr playback is a separate resource/player path.
- SUPERSPRITE_VM=1: include SuperSprite FM+ fallback support (default; set to 0 to omit).
- SOUND_EFFECTS=0: omit sound effects.
- DISK_TRACKS=40: build 40-track double-sided game and save disks (default is 80).
- CHARGEN=c64.rom: optionally use a character ROM supplied by the user.

## Risks and open questions

| Risk | Why it matters | Mitigation |
| --- | --- | --- |
| Drawing speed | The 6809 must redraw the play area and masked actors in software | Dirty rectangles, assembly blitters and fewer redraws |
| Scrolling cost | Wide rooms require frequent screen updates | GIME hardware scrolling and a moving screen window |
| Audio stutter | Long interrupt-masked blits block the 60 Hz music tick | Safe IRQ windowing in Slot 3/7 and strip-chunked blitting |
| Compression CPU overhead | The 6809 has limited processing power | Fast decompression in assembly; decompress once when loading and cache the result in RAM |
| Disk count | Uncompressed game data requires multiple disks | Compress resources individually on disk; measure actual savings before selecting a format |
| Floppy load time | No whole-disk cache equivalent to the MEGA65 | Resource cache in expanded RAM; Drive 0/1 auto-detection; avoid unnecessary disk reads |
| CMOC code size | Calypsi-tuned C may compile larger under CMOC | Spare code banks and module splitting |
| Composite colours | EGA colours only match on RGB | Separate composite palette table |
| Upstream drift | The fork is a snapshot of upstream | Port selected fixes manually |
| Font licensing | Commodore ROM font cannot be redistributed | Ship an original or appropriately licensed font |

## Future expansion

Potential additional games:
- Indiana Jones and the Last Crusade (Amiga).
- Loom (Amiga).
Both require SCUMM v3 interpreter support, which is beyond the current SCUMM v2 engine. Indiana Jones has a compatible Amiga resource layout and can reuse much of the existing conversion infrastructure; engine support is the major additional development task.

## Repository layout

- src/ – Shared Zak engine logic.
- `src/` – Shared Zak/MM engine, with game-specific build switches and opcode tables.
- src/platform/coco3/ – CoCo 3 platform implementation.
- src/platform/coco3/m0/ through m9/ – Milestone test programs.
- tools/coco3/ – Converters, disk builders, link tools and test utilities.
- tests/coco3/ – Automated tests.
The original MEGA65 sources and documentation were removed once the CoCo build no longer used them (only the shared interpreter core and `src/charset.c`, which `mkfont.py` reads for the CHARGEN font, remain).

## Project completion criteria

The port is complete when:
1.  Zak McKracken, Maniac Mansion, Loom and Indiana Jones 3 boot and run on a real 512K CoCo 3.
2.  All four can be played through to completion.
3.  Save/load and disk swapping work reliably across supported disk formats.
4.  The engine runs on both 6809 and HD6309 processors.
5.  Sound effects and available music hardware work without disrupting gameplay or stuttering during screen draws.
6.  Optional xSID, GMC, SSC, and SuperSprite FM+ hardware are safely detected and selected according to priority.
7.  The project builds reproducibly from source using the documented toolchain.


## SCUMM v3 on the CoCo 3 (history: the coco3-v3 work, since merged into main)

A separate line of work on its own branch, coco3-v3 (from coco3-m0): run the v3 demos of Loom and Indiana Jones and the Last Crusade (EGA), then possibly the full games, by extending this engine's v2 interpreter to v3 with ScummVM's v3 code as the reference (ScummVM itself is C++ and can't run on the 6809). Kept off coco3-m0 until it works.
Already shared with v2: 320x200x16 screen, room/actor/cursor drawing, disk and cache code, the PCjr music player (pcjr_player.asm, already playing v3 resources on the demo disks), the Games Master Cartridge and Speech/Sound Cartridge output.
Work:
- Data tools: v3 index (00.LFL: 4-byte object entries, then the v2-style tables) and room-file resources (already read by tools/coco3/pcjrsound.py load_sounds_v3); gameconv/mkgamedisks support for v3 rooms, scripts, costumes, charsets.
- Script interpreter: v3 opcode set (ScummVM script_v3/v4 and v5 opcode tables as the reference): arrays, strings, more variables, verbs, cutscene and override handling.
- Graphics: v3 room image and z-plane (mask) formats, walk boxes and scaling, v3 costume format.
- Text: v3 charsets and message handling.
- Memory: larger rooms, scripts and costumes: rework the memory map; make use of RAM past 512K.
First target: the Loom demo (mostly scripted, little interface), then the Indy demo.
Testing: format tools checked in Python first (no emulator); short headless runs only at milestones.
Status: work in progress on `coco3-v3`; the Python tooling and opcode-table split described below supersede the earlier “not started” status.
Structure (as ScummVM's): one engine, not a fork. ScummVM's SCUMM engine has a class per script version, each deriving from its neighbour and overriding only the opcodes that differ (v5 → v4 → v3 → v3old → v2 → v0/v1; script_v5.cpp, script_v2.cpp ...), while graphics, costumes, actors, rooms and resources are shared with version/feature checks. Here the same: a v3 opcode table and handlers beside vm.c's v2 ones (v2's table as the v3 one with its overrides, as ScummVM has it), the room, mask, object and costume code shared with small format switches, and the version chosen when the engine is built (one per game, as now, so no space goes to the other's code).
Progress (Python, tools/coco3/v3data.py): Loom demo index and resources (stray entries dropped); room pictures (EGA strips), first mask plane, objects and their images, costume pictures all decode correctly; global and room scripts disassemble with descumm -3: about 10K of script code, about 60 instructions, mostly v2's plus about a dozen new (resource locking, charsets, message slots, room colour and screen size, box flags, cursor/userput).
Opcode table split (done): src/mm/script.c's opcode table now comes from script_ops_v2.h (the Maniac Mansion build is byte for byte unchanged); with SCUMM_V3 it comes from script_ops_v3.h, for now a copy of v2's. Handlers stay shared.
Loom demo instructions against v2 (tools/coco3/V3_OPCODES.md): 97 opcode bytes, 67 handlers, compared with ScummVM's tables (v3 = v5's table with the v4 and v3 overrides).
| Group | Count | Work in script_ops_v3.h |
| --- | --- | --- |
| Same handler in v2 and v3 | 23 | none: variables, comparisons, jumps, print, loadRoom, sound, breakHere |
| Same job, v2 has its own handler | 29 | v3 variants decoding v5-style operands: putActor and friends, walking, actorOps, cutscenes, camera, verbOps, drawObject, arithmetic and comparisons, resourceRoutines, roomOps |
| Another instruction at the opcode in v2 | 19 bytes, ~15 instructions | new entries: move (segafix, 160 uses), startScript (79), wait (54), setClass (50), setState, stringOps, cursorCommand, freezeScripts, chainScript, startObject, stopObjectScript, and, getActorWidth, oldRoomEffect |
Object verb scripts not counted yet; they may add a few instructions. Next: the v3 handler variants, then the new entries.
Shared v2 engine: the initial merge brought both games into `src/`, selected by `GAME_MM` / `GAME_ZAK`, but retained duplicate function bodies. The follow-up consolidation gives the 73 previously duplicated functions one definition each, shares actor/VM structures and common declarations, and removes approximately 2,800 lines of duplication. Game-specific operations remain conditional inside the shared functions. Subsequent commits unify camera, walk boxes, dialogs, restart/load flags and sound interfaces. The initial merge commit reports byte-identical builds; subsequent behavioural changes require gameplay regression checks. V3 remains separate and should be rebased/reconciled with this shared engine before integration. See [engine sharing notes](tools/coco3/ENGINE_SHARING.md) for retained compatibility differences and verification.

## SCUMM v3 sound and native mode (Loom, Indiana Jones 3)

Status: built and unit-tested without an emulator; nothing has run on an emulator or hardware since the native changes. One source builds v2 (`GAME=zak|mm`) and v3 (`GAME=loom|indy3`).

- **The v3 build** (Loom, Indy 3; the only one: the packed-disk build and `mkv3disks.py` are gone): the game's original LFL files are on the data disks and boot-disk entry 0 is the LFL directory; rooms, costumes, scripts and sounds are located with `v3_lfl_tables_find` and read from the disk (`diskio_coco.c`: `native_find`, `native_copy`, `diskio_native_sound`). Boot-disk entries after the directory are drivers (1 AdLib/OPLL, 2 MT-32, 3 OPL), then the engine images (`mklfldisks.py --drv-adlib --drv-mt32 [--drv-opl]`). Disks built before the driver entries must be rebuilt.
- **Sound area**: six 8K blocks ($2F-$34) plus `SOUND_SPILL` (0x600 bytes of block $35, taken from the v3 heap: `INV_HEAP_SKIP`), so Loom's largest MT-32 sound (56) fits. No free MMU blocks remain.
- **Music**: no Amiga conversion. MT-32 resources are sent as stored (Loom; MT-32 takes precedence over AdLib). AdLib resources are converted on the CoCo as the song starts, by the overlay driver (`opll_player.asm`, `adlib_native`): for the YM2413 each instrument maps to the nearest of the 15 ROM instruments (the worst-matching most-used one gets the user slot), tempo events are rewritten, and the block is marked converted (+6 = $81) so a replay skips the work. The OPL build (`OPL_DRV`, `DRV_OPL.BIN`, `opl_notes.asm`) loads the game's OPL2 patches as stored.
- **Overlay**: the driver loads into block $3E at offset $1000 (linked at $9000, slot 4); entries: init, begin, tick, silence, adlib_native.
- **Known limits**: the conversion masks interrupts for up to a few seconds at song start; OPL drums are best effort and ignore velocity; remaining v3 opcodes are approximations (see `tools/coco3/V3_OPCODES.md`); Indy 3 native disks not yet built; bank headroom is small (Loom bank 4: 47 bytes free, bank 6: 23).
- **To validate on hardware**: native Loom and Indy 3 boot and play; MT-32 and OPLL playback; OPL detection and register layout on the Multi-Pak card; the song-start stall.

## Recent optimisation and validation record

- Drawing permits interrupts; the IRQ frame hook restores the exact MMU mappings. Cache page copies have their own interrupt protection because the xSID driver maps slot 4.
- Text spans, object restoration, palette epochs, actor order/canvases, masks, empty cache slots and exact dirty/damage/composite rectangle merging reduce repeated work. Aggregate FPS remains unmeasured.
- Guarded Zak SID-shadow copying reduces dynamic 6809 instructions from 143 to 71 while preserving 25 SID writes. Guarded MM state swaps save 140/126 instructions per call; the native 31-step table builder runs only when rebuilding tables. Unknown patterns retain the original translation. These counts are not cycle or FPS measurements.
- Before Claude’s PCjr/shared-engine changes, both games compiled, linked and packaged with default audio and real xSID drivers using CMOC 0.1.86 and LWTOOLS 4.25. That integration fixed graphics/fixed-data overflows and added mandatory link-map checks. Its memory margins do not describe the newer engine.
- Seven disk-free optimiser tests and three map-layout tests passed for that integration. The later compiler-warning cleanup also ran these suites; no emulator is required:

```sh
python3 -m unittest discover -s tests/coco3 -p 'test*optimizer.py'
python3 -m unittest discover -s tests/coco3 -p test_engine_map.py
make -f Makefile.coco3 m5 GAME=zak BUILD=build/check-default XSID=0
make -f Makefile.coco3 m5 GAME=mm BUILD=build/check-default XSID=0
```

`make -f Makefile.coco3 test` uses an emulator. Use separate `BUILD` directories or clean when changing options. Real xSID generation also needs `py65` opcode metadata and the user’s C64 disks; without disks it builds a silent stub. Do not distribute generated game-derived drivers or resources.

## Next priorities

See "Where it stands", at the top.


## Compiler-warning cleanup — 15 November 2026

CMOC 0.1.86 previously reported 65 warnings in the Zak engine and 75 in MM
(excluding the upstream pragmas filtered by the old recipe). Both now build
with zero warnings under `-Werror`. Allocator, shared VM, page-loading and
interrupt-helper declarations match their definitions. Byte-sized interfaces
have explicit conversions, MM text styles and heap strategies use byte
parameters, and the mapped costume table has an explicit maximum-size view.
German text uses literal font codes to avoid CMOC's hex-escape concatenation
behaviour. The unused MM saved-PC local retains the full 16-bit return type.

Upstream Clang pragmas are excluded from CMOC preprocessing. The engine
recipes now propagate compiler failure, delete stale assembly/object outputs
before compiling, and track the CoCo compatibility headers as dependencies.
A regression test covers stale-output rejection for both compilation rules.

Both games compile, link, pass map checks and package with default audio,
real xSID drivers, and `SSC_MUSIC=1 SUPERSPRITE_VM=0`: six combinations,
all warning-free. The integrated PCjr player is included. Eleven static
tests pass (seven optimisers, three maps and one compile-failure test).
No emulator, gameplay or listening tests were run. These warning fixes
change generated code; the earlier sharing-only byte-identical result is
historical. Real-xSID bank 4 is valid but has just 7 bytes of headroom.

## Equivalent compatibility branch consolidation

Shared class tests, inventory-first object lookup, script-running queries,
actor-presence checks and equivalent UI/variable/declaration paths replace
fork-specific copies. Scheduler policy, resource formats and saved state
remain distinct where needed. Six warning-free build/package combinations
and fifteen static/native-host tests pass without an emulator. Linked code
is 54 bytes smaller for Zak and 35 for MM; the xSID sound bank still has only
7 bytes free. See the engine sharing notes for test boundaries.

## Frame-rate counters (PERF_STATS=1)

`make -f Makefile.coco3 GAME=... PERF_STATS=1 BUILD=...` builds a debug engine that
counts, per game cycle, how many vsyncs it took (`src/platform/coco3/perf_stats.c`,
called from `vm.c`), and every 64 cycles writes one line at the top of the screen
(`perf_show.c`): `1:nnn 2:nnn 3:nnn 4:nnn 5:nnn Mnnn Onnn`. The first five are how many
of the 64 cycles took 1, 2, 3, 4 and 5 or more vsyncs (60 / vsyncs is the updates a
second), M the longest cycle, O the script opcodes run a cycle. A big M is a load or
stall. Off by default; it is tight on bank space for the v3 games (3-66 bytes free).

### Indy 3 MT-32 music (Darasco's CD32 port)

`tools/coco3/mkindymt32.py CD32DIR EGADIR OUT` converts the 12 'ROL ' MIDI tracks of the Amiga CD32 homebrew port (monkey2.000/.001; sounds 29 35 38-42 54 66 67 69 70, the EGA game's ids) to Roland resources in Loom's form (`rolandsound.midi_to_ro`), writes them as `88.LFL`, repoints the EGA `00.LFL` sound table at them and keeps each track as `midi/NN.mid`. Put `00.LFL` and `88.LFL` over the EGA LFLs and make the disks (`make -f Makefile.coco3 m5lfldisks GAME=indy3 V3_GAMEDIR=<dir>`, or `mklfldisks.py --game I`) (that disk set is the MT-32 one: with a MIDI Maestro present the music is the 12 Roland tracks (the other music, sounds 53 and 74, has no MT-32 version) and the effects play as the DOS PCjr resources (below); its scripts are told the card is AdLib, `sound_v3_card` 3). The Roland resources are `size, 2 bytes, C8 01, track` (Loom's upgrade has C8 00; Indy 3's own PCjr music is priority 200, so `C8 00` would pass for Roland there: `rolandsound.load_roland(dir, flag)`, `v3_native_roland`). A track loops (ends with FF) if the game's own PCjr version of the sound never ends (sounds 38 40 41 42 66 67 69 70), else stops: the CD32 data has no loop marker the RO format could use. Unit-checked only: `rolandsound.load_roland(OUT)` reads them back and `Player` plays all twelve through; nothing has run on an MT-32.

Indy 3 effects (native mode): a sound with no music version (the 59 effects, and music 53 and 74 on an MT-32 disk) is its PCjr resource, the block the LFL starts with, played by the resident `pcjr_player.asm` (ScummVM's Player_V2, PCjr mode, run on the 6809 from the DOS bytes as in v2) through `pcjr_effect` (sound.c, shared with v2): on the Games Master Cartridge if there is one, else the Speech/Sound Cartridge's AY (needs `SSC_MUSIC=1`), a lower priority not cutting a higher. `v3_fx` in sound_coco.c hooks it after the MT-32 and AdLib starts decline a sound. Loom keeps its silent non-Roland sounds. Not run anywhere: all 73 Indy resources play through `pcjrsound.PlayerV2` without error, but v3 may differ from v2 (ScummVM's Player_V3) in details. Native v3 builds also stub sound.c's directory-based `sound_play` (dead there): bank 4 went from 53 to 402 bytes free.

Loom native with neither an MT-32 nor an AdLib (a GMC, or an SSC in an `SSC_MUSIC=1` build): its sounds play as their PCjr resources through the same `pcjr_effect` path (music and effects alike, one sound at a time by priority; stopMusic stops it), and `sound_v3_card` is 1, so its scripts ask for the PCjr set. With an MT-32 or AdLib present Loom is as before. Built, not run.

`v3_native_mask` (the object mask decoder) is `mask_dec.asm` in native builds (the C stays for the others); `tests/coco3/test_mask_dec.py mask_dec.bin mask_dec.map` checks it against a Python copy of the C over 3000 random good and broken streams (lwasm -fobj, lwlink --format=raw with `section code load 4000`). Bank 3 gained 95 bytes.

The packed-disk v3 build (`V3_NATIVE_LFL_PROTOTYPE=0`, `mkv3disks.py`, `m5v3disks`, `SCUMM_V3_PACKED`, its sound directory and `provide_entry` code) is removed: v3 always reads the LFL files, `SCUMM_V3_NATIVE_LFL` and `SCUMM_V3_LFL_DISK` are gone (v3 is `SCUMM_V3`), and the full-height flags are fixed on for loom, indy3 and monkey. `GAME=monkey` (v4) is parked and was never on the LFL path.

## V3 opcode audit against ScummVM — 17 November 2026

`tools/coco3/V3_OPCODES.md` now records the result. The main finding: the
v3 object code header differs from v2's (walk-to is two pixel words at
bytes 11-14, direction/height at 15, name offset at 16), and `struct
object_code` read the v2 layout in the v3 builds. Fixed under `SCUMM_V3`
(`OBJ_WALK_X/Y`); the v3 walk-to users were moved to pixels. Also done:
saveRestoreVerbs (save, restore, delete), actorFromPos, setOwnerOf (object
table too), waitForSentence (script variable 33). New `src/script_v3_obj.c`
(bank 4) holds two helpers because bank 1 is full (14 bytes free on Indy).
Free bytes now: Indy bank 0/1/2/3/4/6 = 183/14/139/152/100/71, fixed code 7,
fixed data 12 (the verb save arrays took 44). The v2 engines are unchanged
(zak ba0a7de5, mm 2d2624a9). Not run on hardware or an emulator.
Open: drawBox, string storage, getStringWidth, the room fades, image verbs.
