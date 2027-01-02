# How CoCoSPUTM works

Notes for people who work on the engine, or wonder how it does it. To play, start with the [README](README.md); to build, with [BUILD.md](BUILD.md).

## The engine

MEGASPUTM's own logic files (vm, script, resource, actor, walk_box, inventory, ui_strings) compile under CMOC and run on the CoCo: one set in `src/` for both games, `GAME_MM` switching the parts that differ (Maniac Mansion's came from upstream's 1.x-mm branch; `tools/coco3/mergegame.py` made the merge). `tools/coco3/banklink.py` links them with the CoCo platform layer into fixed code and 16K banks that take turns at $2000-$5FFF (see Code banks below); `gfx_coco.c`, `diskio_coco.c` and `engine_coco.c` connect the engine's graphics, disk and timer calls to the M3 and M4 code. Sound is connected through `sound_coco.c`; bank 4 contains sound, utilities and startup/allocator code. Link-map checks enforce section bounds.

    make -f Makefile.coco3 m5disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

Boot `build/coco3/m5/zak/ZAK1.DSK` (or `mm/MM1.DSK`) with `DOS` (Disk BASIC 1.0 has no such command: `LOADM"SPUTM":EXEC` works too). In MAME, Zak plays its intro (the Lucasfilm logo, the title, the dream, the credits) through to his apartment; Maniac Mansion shows the kid selection and, once two kids and START are clicked, its intro through to the sidewalk in front of the mansion, with the verbs up. `tools/coco3/mame_m5_test.lua` runs either game and logs each room change; `tools/coco3/simengine.py` runs the engine in the headless harness.

Rooms scroll with the GIME's hardware scrolling. The screens use its 256-byte virtual line (HVEN), so each row is 512 pixels wide and 320 of them show from the horizontal offset. A screen's play area holds a window of 64 room strips. While the view stays inside that window, scrolling only changes the offset at the next flip and copies in the strips that come into view; objects drawn the same way as before aren't copied again. A room up to 512 pixels wide never leaves its window. In a wider one (up to 960 pixels), the window moves, with one full redraw, when the view reaches its edge. The text rows don't scroll: a GIME timer interrupt sets the offset at the picture's top line and resets it below the picture (`SPLIT_SCROLL`, on by default; with `SPLIT_SCROLL=0` the text is moved along its row instead). With the split, a one-strip pan step (8 pixels) is shown as two halves: the new screen goes up 4 pixels short of its place (the offset's finest step) and moves the rest half an update later. In MAME, the copy this avoids takes about 150 ms on a 6809, once for each screen at every scroll step. The screens take 7 blocks each (51,200 bytes, up from 32,000); the resource cache gave up 40K for them, and has a nominal 92 KiB without xSID or 76 KiB with it, less active sound reservations. On a CoCo 3 with a 1MB or 2MB RAM expansion, the engine finds the extra memory at start-up and uses all of it as resource cache too, up to 1.5MB more. In MAME, `-ramsize 2M` is detected as 192 extra blocks.

## Memory map

The CoCo 3 MMU maps 8K physical blocks (`$00`–`$3F` on a 512K machine) into the 64K CPU address space ([memmap.h](src/platform/coco3/memmap.h) has the full physical block table):

| CPU range | Slots | Contents | Physical block(s) |
|---|---|---|---|
| `$0000`–`$1FFF` | 0 | Low code (`room`, `fdc`, `input`, `font`, `actor_scale`), stack (`<$0600`), low BSS | `$39` |
| `$2000`–`$5FFF` | 1–2 | Active 16K code bank (or 8K bank 5) | `$18`–`$21`, `$3C`–`$3D`, or bank 5 |
| `$6000`–`$7FFF` | 3 | Fixed code: C runtime, IRQ/FIRQ hooks, platform layer, bank thunks | `$3B` |
| `$8000`–`$DFFF` | 4–6 | 24K data window: mapped resource (`res_mapped`), near data (`UNMAP_DS`), or drawing scratch | dynamic |
| `$E000`–`$FDFF` | 7 | Globals, `vm_state` (`$FE00`–`$FEFF` vectors, `$FF00`+ I/O) | `$3F` |

On 1MB/2MB expansions, extra blocks past `$3F` are detected at startup and added to the resource cache.

**Why 512K (and not 128K):** Although C64 *Maniac Mansion* and *Zak McKracken* ran in 64K (hand-tuned 6502 assembly, 160×200 multicolor `~10K` video, and hardware sprites), CoCoSPUTM targets a 512K CoCo 3 (`64 × 8K` blocks): double-buffered 320×200×16 HVEN screens (`112K`), decoded room/mask/actor buffers (`~112K`), resident C code banks (`~100K`), and the `64K` resource + `16K` inventory heaps + sound/xSID buffers far exceed a stock 128K machine (`16 × 8K` blocks).

## Code banks

A call within a bank, or into fixed code, is direct. A call into another bank goes through a thunk that switches the MMU there and back (`banklink.py`), so files that call each other often should share a bank.

Loom, Indy 3 and Monkey Island share one layout, in the block above `E_C` in `Makefile.coco3`:

| Bank | What it holds |
|---|---|
| 0 | the VM, the object table, actor masking, v3 effects |
| 1 | the script interpreter |
| 2 | actors, resources, inventory |
| 3 | graphics and object drawing |
| 4 | sound, background repair, text, loading, v3 saves, Loom's picture verbs |
| 5 | v3 saves/menus/strings (Monkey `$36`), or font/text helpers in the screen-tail block (Loom/Indy 3) |
| 6 | walking, disks, heap, room loading |

A file that only some games have goes at the end of its bank. Keep it that way: move a file for all three, not for one.

Zak and MM share their own, older layout (the other `E_BANKn` lines): VM; scripts, walk boxes and inventory; actors, resources and disks; graphics; video, sound and utilities.

For the exact lists of one game:

    make -s -f Makefile.coco3 GAME=indy3 --eval 'pb: ; @$(foreach n,0 1 2 3 4 5 6,echo $n: $(notdir $(E_BANK$n));)' pb

Every build prints the free bytes in each bank, and `check_banks` and `check_calls` (part of the build) look for bank-switching mistakes.

## Rooms: decoding and the viewer

`src/platform/coco3/room_asm.asm` decodes a room's picture (column-wise RLE, 16 colours) into 8-pixel strips in its own memory blocks, decodes its mask, draws object images over it, copies the visible 320 pixels to the screen and draws text in an 8x8 font (`font_data.asm`, made by `tools/coco3/mkfont.py` from Daniel Hepper's public domain font8x8). `tools/coco3/roomgfx.py` is the reference: it decodes the same way in Python and renders rooms to PNG.

    make -f Makefile.coco3 m4disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

`build/coco3/m4/zak/ZAK1.DSK`: `LOADM"SPUTM":EXEC`, then `,` and `.` scroll, SPACE and P change room, O shows objects, M the mask, A runs through every room. In MAME the slideshow shows all 59 Zak rooms and 53 Maniac Mansion rooms with every room's picture matching the reference byte for byte (`tools/coco3/mame_m4_test.lua`). Objects are all drawn at once here; the game draws only those whose state says so once scripts run (M5). Decoding takes about 1.1 s for a 320-pixel room and 3.5 s for the widest (960 pixels); that is for the speed pass (M8).

## Actors

`src/platform/coco3/actor_asm.asm` draws each actor into a canvas of a byte per pixel (the costume's cels decoded, mirrored when the actor faces left, coloured through the actor's palette), clears the pixels that the view mask covers (the room's mask with each drawn object's mask over it), and puts it on the screen over the background and objects. The play area is drawn on the hidden one of two screens and the screens are swapped at vsync, so actors don't flicker; each screen only redraws where its actors were, unless the background changed. In MAME, Zak wakes up, walks to his desk and, when clicked about, to the bed (behind it), the door and back; Maniac Mansion's kids stand on the sidewalk after its intro. Drawing actors slows the intro down noticeably; making it fast is the speed pass (M8).

## Text

Zak and Maniac Mansion have one font of 8x8 letters. It is in the PC game's program file, packed by EXEPACK: `mkfont.py --exe` unpacks it and finds the letters by the shape of A and H. The odd apostrophe is theirs.

Loom, Indy 3, Monkey Island and the Passport sampler all run in 320x200 with their own fonts (`99.LFL` and `98.LFL`, or `901.LFL` to `904.LFL`): letters of their own widths, speech straight over the picture with no box behind it, each letter outlined or shadowed in black as the game asks, and the picture put back when the speech goes. `tools/coco3/mkcharset.py` packs the fonts; `src/script_v3_font.c` and `v3_font.asm` draw them. The build needs the font files, which come with the game.

## Game disks and the resource check

`tools/coco3/mkgamedisks.py` packs the converted rooms onto 80-track double-sided disks (with every sound: Zak 3, Maniac Mansion 2; 40-track: Zak 5, Maniac Mansion 3). Each game's opening (intro, title music, first room) goes first on disk 1, so it plays without a disk swap, and every costume and script is copied onto every disk (`SHARE=1`, the default), so only a room on another disk ever asks for a swap; and rooms are laid out in walking order (a breadth-first walk over the exits found in each room's scripts, from where play starts), so rooms you walk between share a disk: with every sound, 25 of Zak's 80 exits and 26 of Maniac Mansion's 124 lead to another disk, against 41 and 45 in file order (`--file-order`); music only, 4 for Zak and none for Maniac Mansion, which fits on one disk. In MAME use 80-track drives: `-ext:fdc:wd17xx:0 525qd` (or `-ext:multi:slot4:wd17xx:0 525qd` with a Multi-Pak). The boot disk keeps a small Disk BASIC file system for the engine; everything else is raw sectors with a label and a directory of every room (disk, sector, length, checksum). The engine reads them itself, without Disk BASIC (`src/platform/coco3/fdc_asm.asm`), a track per disk revolution, and asks for the next disk when a room is on another one.

For SCUMM v3/v4 (`tools/coco3/mklfldisks.py`), the boot disk holds the engine, music drivers, and a 256-entry LFL directory (`disk, sector, length`), so the engine looks up any `NN.LFL` regardless of which data disk holds it. Because numerical file order scatters early-game rooms across disks (e.g. Indy 3's `92.LFL` diary, `88.LFL` MT-32 tunes, and `73.LFL` gym on disk 4, or Loom's `69.LFL`/`70.LFL` intro and `82`–`85.LFL` tunes on disk 4), `mklfldisks.py --order` packs `tools/coco3/order/indy3.txt` and `tools/coco3/order/loom.txt` in story/walkthrough order first: opening, Act 1, and music files go on `lfl-data-02.dsk`, mid-game on `03`, and late-game on `04`. Unlisted tail files use first-fit into earlier disks' leftover slack so neither game spills onto a 4th data disk. Monkey Island keeps its original 1-to-a-disk `DISK01`–`DISK04.LEC` layout (`lfl-data-02` through `05`), and Passport splits `DISK01.LEC` into three self-booting disks (`--split-at`).

    python3 tools/coco3/gameconv.py dos /path/to/zak-pc gamedata
    make -f Makefile.coco3 m3disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

`build/coco3/m3/zak/ZAK1.DSK` (and the rest of the set) then checks every room: `LOADM"SPUTM":EXEC`. In MAME all of Maniac Mansion loads in 87 s and Zak in 124 s, checksums matching; `tools/coco3/mame_m3_test.lua` runs it, swapping disks when asked.

### Why no OS-9 (and what that means for hard disks)

The engine boots bare-metal from Disk Extended Color BASIC (`DOS`) rather than running under OS-9 / NitrOS-9. It needs direct ownership of all 512K (64 × 8 KiB GIME MMU blocks in `$FFA0–$FFA7`) for the double-buffered 16-colour display, composite strip ring, banked code segments, and the 76–92 KiB resource cache, as well as direct control of the GIME (`HVEN` scrolling, vsync IRQ), raw WD1793 FDC (`NMI`/`HALT`-timed reads), and Multi-Pak sound/input cartridges (`$FF7F`) without OS-9 kernel memory overhead or driver mediation.

For hard-disk users, that means there is no native OS-9 `/H0` file install—the engine reads raw packed sectors from `.DSK` images rather than an OS-9 filesystem. With standard floppy builds on a CoCoSDC (which mounts two `.DSK` images at once as Drive 0 and Drive 1), `diskio.c` probes Drive 1 before prompting for a swap in Drive 0, so Maniac Mansion runs swap-free and Zak swaps are halved, while larger multi-disk games (Loom, Indy 3, Monkey Island) still swap `.DSK` images between slots.

For swap-free single-image play on a CoCoSDC, build with `SD=1` (`COCOSDC_SD=1`). That packs the entire game into one `.DSK` (`<GAME>_SD.DSK` or `lfl-sd.dsk`) past 80 tracks: sectors `0–629` stay on Side 1 of tracks `0–34` so `DOS` boots `SPUTM.BIN` from Track 34 via normal FDC emulation, and sectors `630+` continue linearly from Track 35 Side 0 (`LSN 1260`) onward. `sdc_read_run()` in `src/platform/coco3/fdc_asm.asm` reads those 256-byte sectors directly via CoCoSDC Command Mode (`$FF40 = $43`, `$FF48 = $80` Read Logical Sector on Drive 0 with 24-bit LSN in `$FF49–$FF4B`, 16-bit transfers from `$FF4A/$FF4B`), leaving Drive 1's standard FDC path intact for save disks.

## 6809 and 6309

One build runs on either CPU: at start-up the programs check whether the CoCo 3 has a Hitachi HD6309 (`$10 $4F` is CLRD on a 6309 and CLRA on a 6809). On a 6309 they switch it to native mode, where most instructions take fewer cycles, and the assembly takes its 6309 paths: block moves (TFM) and 32-bit loads for room decoding, strip and mask copies and the screen copy. Floppy reads drop back to 6809 mode for each sector, since the halted transfer is timed for it. On a 6809 everything runs as 6809 code. The C is 6809 code either way (CMOC has no 6309 code generator). In MAME, from the same disks, Zak's intro reaches his bedroom about 15% sooner on the 6309 (`coco3h`) than on the 6809 (`coco3`), and loading, decoding and scrolling every room takes 483 s instead of 615 s, every room matching the reference on both.

    make -f Makefile.coco3 ... SUPERSPRITE_VM=0  # leave out SuperSprite FM+ music (default 1)
    make -f Makefile.coco3 ... SSC_MUSIC=1       # also play music on a Speech/Sound Cartridge (default 0)
    make -f Makefile.coco3 ... SOUND_EFFECTS=0   # music only: no sound effects on the game disks (default 1)
    make -f Makefile.coco3 ... DISK_TRACKS=40    # 40-track game disks (default 80)
    make -f Makefile.coco3 ... CHARGEN=c64.rom   # the font from your own Commodore character ROM

Run `make -f Makefile.coco3 clean` after changing it. `make test` runs the 6809 paths (the headless harness emulates a 6809); the 6309 paths are checked in MAME's `coco3h` (`tools/coco3/mame_m4_test.lua` compares every room's picture with the reference).

## Playing: details

- The cursor (MEGASPUTM's crosshair) is drawn in software from the engine's main loop and hidden in cutscenes.
- Saved games are ordinary files (`ZAK01.SAV`, `MANIAC01.SAV` and so on) on any `DSKINI`-formatted RS-DOS disk, in drive 0 or 1; see BUILD.md, Saving. F1 is help, F2 is the save screen and CTRL restarts; in Zak and Maniac Mansion the digit keys are the PC's function keys (0 help, 5 save/load, 8 restart), elsewhere they type digits. In all four games "." skips the line being spoken and ";" and "," make text faster and slower. Either joystick button clicks in Loom; in the other games the second button is the override (skip cutscene) key, like BREAK; the engine asks for the save disk, then for the game disk again when it needs one. In MAME, Zak saves and loads a game this way and Maniac Mansion saves one.
- Zak's flashlight shows a 48 x 32 window of the dark room around the cursor.
- Inventory objects have a 16K heap of their own, as on the MEGA65.
- Memory: Disk BASIC is gone once the loader hands over (the engine never returns to it), so all 512K is the engine's. The resource heap is 64K, the size MEGASPUTM's 8-bit page index allows; every resource read from disk is also copied into a cache in reusable blocks and tails (nominally 92 KiB without xSID / 76 KiB with it, less active sound reservations; `memmap.h`), so one the heap has dropped comes back without a disk read or a disk swap. Saves are written to their slot as the game produces them, header last. `CACHE=` in `tools/coco3/mame_m5_test.lua` logs hits and disk reads.

- Room changes fade out and in as on the MEGA65: a box closing over the play area and opening on the new room, 20 frames each (Maniac Mansion only fades out, as upstream). Room colour changes (Zak's `roomColor`) set the GIME palette, so on the CoCo they also recolour actors and text drawn in that colour until the next room; Maniac Mansion's per-actor colour copies are remap tables.

- 0 shows the help screen (MEGASPUTM's HELP key): credits and the CoCo's keys; any key goes back to the game.

## Sound

Sound needs a cartridge; the CoCo's own 6-bit DAC is not used for it, as mixing and playing samples there costs too much speed. Zak and Maniac Mansion play the DOS version's PCjr sound effects (`PCJRDIR`) on a Games Master Cartridge or the Speech/Sound Cartridge; without `PCJRDIR` they have no effects.

**Loom, Indy 3, Monkey Island and Passport sound effects.** With an FM chip (SuperSprite FM+, or an OPL on the Multi-Pak), the games' own AdLib effects play (`sfx_ovl.c` and `ovl_sfx.asm`, a port of ScummVM's AD player; on the YM2413 approximately, as it has one user instrument). They play beside an MT-32's music too, with both cartridges in a Multi-Pak, as ScummVM can mix the two; only Loom with an MT-32 has none, as its Roland upgrade has its own. Otherwise their PCjr effects play on the Sound/Speech or Games Master Cartridge. The two players are overlays sharing one block (`DRV_SFX.BIN`, `DRV_PCJR.BIN`), and only the one for the hardware found is loaded. On Monkey Island and Passport, `sfx_ovl.c` also packs already-heard AdLib effects (`AD` blocks, 1 byte ID + 1 byte length + payload) into a variable-length RAM pool instead of re-reading them from disk: `1,024` bytes inside `DRV_SFX.BIN` in `$34` (freed on Monkey Island by moving `V4_NAMES` to the top of `$35`, leaving `INV_HEAP_SIZE = 0x1C40`) plus `2,432` bytes (`0x0980` at `$1480` in `$2B` when no MIDI/MT-32 music driver is active), for `3,456` bytes total on Monkey Island (`2,432` bytes on Passport).

Music plays on a SuperSprite FM+ (YM2413) when one is found at start-up. Without one, the engine looks for a Tandy Speech/Sound Cartridge (in any Multi-Pak slot but the floppy controller's) and plays the game's PCjr three-voice sound on its AY-3-8913 (`SSC=1`, the default; `SSC_SLOT=1`-`4` forces a slot). SSC initialization and each cartridge bus access run briefly at 0.89 MHz, which supports unmodified cartridges; the game returns to 1.79 MHz between accesses. The CoCo finds the SuperSprite by its YM2149, which reads back what is written to it, and writes the YM2413 from the 60 Hz tick. Both cartridges use $FF7C-$FF7E in their usual jumper setting, so only one can be fitted; the SuperSprite must be in its native ($FF7x) setting.

**Zak and Maniac Mansion** have PCjr sound from the PC version's files (`PCJRDIR`), and SID music from the C64 version's disks (`C64DISKS`, for an xSID). Their FM+ music, and the AY version of it (`SSC_MUSIC=1`), can only be made from data converted from the Amiga disks: `gameconv.py extract DISK1.ADF DISK2.ADF OUTDIR --keep-sounds`, then `fmmusic.py` and `aymusic.py` turn its tracks into notes. Data from the PC version has none.

The M9 test program plays the music tracks. Its disks are `build/coco3/m9/GAME/M9A.DSK` and on, each holding a range of sound ids. Boot one with `RUN"PLAY"`, then point at a cell and click, or press A-Z: green cells are music. BREAK stops it. The game loads each room's sounds with the room.

To hear the music in MAME, see `tools/coco3/mame_music_test.lua`; it runs the demo with a cartridge in a Multi-Pak (`-ext:multi:slot1 ssc` or `ssfm`) and records the result. The Speech/Sound Cartridge needs its ROMs (pic-7040-510.bin and sp0256-al2.bin) in a `coco_ssc` folder on MAME's ROM path; MAME's YM2413 needs `ym2413_instruments.bin` in a `ym2413` folder.

## Audio and development options

- Zak and Maniac Mansion are built with C64-derived xSID playback by default (`XSID=0` leaves it out, and gives the resource cache 16K more). A SID found at start-up plays the music ahead of the other devices. Supply `C64DISKS="SIDE-A.d64 SIDE-B.d64"`; Zak also needs `C64BOOT=BOOT.d64`. Without disks the build uses a silent stub. Generation needs `py65` opcode metadata, without executing an emulated CPU.
- Zak and Maniac Mansion built with `C64DISKS="SIDE1.d64 SIDE2.d64"` (the two sides of that game's C64 disk) draw the C64 version's characters in place of the DOS ones, at half width, for speed. Leave `C64DISKS` out for the DOS characters. Use a separate `BUILD` directory, or clean, when switching. The game disks carry those costumes' own bytes and the CoCo converts them as they load; characters the C64 version lacks stay as DOS ones, as do Maniac Mansion's plant, flame, car and sparks and its costume 24. 
- `WALK2=1` (the default for Loom, Indy 3 and Monkey Island, so for the Passport sampler too) makes walking actors, and a camera following one, cover two steps each update; `WALK2=0` takes one step, as the original does. It is for playing while updates run at about half the game's rate: the ground is covered at twice the speed, the legs animate as before, so feet slide, and a scripted walk or a script that looks for an actor at an exact spot may behave differently. Use a separate `BUILD` directory, or clean, when switching.
- Loom, Indy 3 and Monkey Island: with a SID (xSID) in Multi-Pak slot 1 and the floppy controller in another, all sound is the PCjr version played on the SID (square waves; the noise voice borrows a free or the quietest voice), ahead of an MT-32, AdLib or GMC. Simulator only so far.
- `PCJRDIR=path` adds resources from your DOS game's directory for the GMC SN76489 or runtime conversion to SSC AY output. The Makefile has no `XSID_MUSIC` or `GMC_MUSIC` switches; `SSC_MUSIC` defaults to 0 (above).
- `make -f Makefile.coco3 pcjrdemo` builds the standalone player; `tools/coco3/pcjrdemo.py` packs v2/v3/v4 demo resources from your own files. Build support does not establish listening or gameplay validation.
- Other-drive checks, PAL/NTSC handling, expanded RAM and RGB/composite switching exist in the platform. Their hardware behaviour remains part of validation.
- Loom games saved by a build from before 28 December 2026 don't load: a saved game now holds 12 characters, not 10.
- MT-32 set-up: Loom and Monkey Island send a reset and nothing more, as LucasArts' own drivers send no SysEx and play on the factory sounds (every tune starts with all notes off). Indy 3's tracks are iMUSE's, so the MT-32 is set up as iMUSE's driver does: tuning, reverb, voices for each part, the drum map, every patch's bend range and reverb switch, then each part's volume and pan. `tests/coco3/test_mt32_asm.py` checks it all against `rolandsound.py`. Loom's Overture (50K) is written shorter on the disks, with the same notes, to fit.
- Monkey Island with a MIDI Maestro and an MT-32 plays LucasArts' Roland upgrade: put its `DISK09.LEC` beside the game's files and the build adds the 19 tunes to the boot disk. A tune is read from the boot disk when it starts, so keep that disk in the second drive to save swapping. Without `DISK09.LEC` an MT-32 is not used, and the music is the AdLib or PCjr version.
- Monkey Island and the Passport sampler play the game's AdLib music and effects with an FM chip. The two longest tunes (Monkey Island's title for the MT-32 or the AdLib, 21-23K) borrow 8K from the characters, so they start only where no character on screen is in it.
- The Passport sampler has no Roland music, but its tunes are Loom's, Indy 3's and Monkey Island's, so with those games' Roland files the build gives it all 17 (`tools/coco3/passroland.py`; one is a 9-second piece cut out of Monkey Island's title music). They play on the MT-32's factory sounds, but for the eight instruments Indy 3's tunes use, which are set up as iMUSE does. Nine more play in rooms the sampler leaves silent.
- Changing rooms takes about 3 to 16 seconds, most of it the processor's (measured in the fast emulator with a model of the floppy, not on hardware). The game's files are read in runs of up to 18 sectors and kept while a room loads (`v3_lfl_disk.c`, `lfl_copy.asm`). On 80-track disks the head steps at 6 ms a track; if a read fails, the driver goes back to 30 ms for good, for an older drive (`fdc_asm.asm`, `tests/coco3/test_fdc.py`).
- In Indy 3, "i" shows the IQ points.

## Test suite

- **Unit & simulator tests** (no game disks required): `python3 -m unittest discover -s tests/coco3` covers the 6809/6309 fastsim core (`test_fastsim.py`, `test_fastsim_6309.py`, `test_fastsim_fdc.py`), audio WAV rendering (`test_audiowav.py`), link-map/optimizer checks (`test_engine_map.py`, `test*optimizer.py`), and C/asm module tests.
- **Milestone harness**: `make -f Makefile.coco3 test` builds M0, M2, M3, and M4 and runs them in `coco3sim.py`.
- **Game-disk & hardware-behavior checks**: `test_v2_sound.py`, `test_mt32_sim.py`, and `test_split_scroll.py` verify built disks; full-game robot walkthroughs (`monkey.py`, `indy3.py`, `zak.py`, `maniac.py`) and profiling (`profile.py`) are in [PLAYTESTING.md](PLAYTESTING.md).

## Fast emulator

`tools/coco3/fastsim.py` plays a built game on the PC, with no CoCo, ROMs or MAME. It is the headless harness (`simengine.py`, `coco3sim.py`) with its 6809 and GIME rewritten in C (`fastsim.c`): over 2,400 frames of the Passport's opening it leaves the same RAM and the same cycle count, and takes 0.2 s where the Python one takes 41 s. So a whole game can be played through by a script, again after every change; the Passport's demos were debugged that way.

    GAME=monkey SPUTM_BUILD=build/pass python3 tools/coco3/fastsim.py build/pass/m5/monkey/lfl-disk-*.dsk \
        --run 4800 --click 40,27 --every 500 --run 9000 --sheet indy.png

That starts the sampler, clicks on Indiana Jones and saves a contact sheet with a picture every 500 frames, each with its frame and room number. `SPUTM_BUILD` is the build's `BUILD`, `GAME` its game. The steps (`--run`, `--click`, `--cursor`, `--key`, `--png`, `--every`, `--sheet`, `--save`, `--load`) are done in the order given; `--help` explains them. `--save` keeps the whole machine, code included, so `--load` it into the same build only.

It needs a C compiler (`cc`, or `$CC`; it builds `build/fastsim/fastsim.so` by itself, on Linux or WSL) and `pip install MC6809 Pillow`. From Python, `fastsim.FastEngine` has the same steps as methods, reads and writes the engine's variables by name (`byte`, `put`), stops at any function (`hook`) and tells which code writes to a piece of RAM (`watch`, `writes`).

**[PLAYTESTING.md](PLAYTESTING.md)** tells how a robot plays the games through in it, and how to write a walkthrough for it.

What it isn't: a real CoCo. By default, disks take no time and sound is silent (512K, 6809). Add `--6309` (or `FASTSIM_6309=1`) for Hitachi 6309 native mode (`test_fastsim_6309.py`), `--fdc-timing` (or `fdc_fail_once` in Python) for floppy seek/read timing and error injection (`test_fastsim_fdc.py`), and `--wav out.wav` (`tools/coco3/audiowav.py`, `test_audiowav.py`) to render GMC/SSC audio. Other sound cartridges (`coco3sim.py` has those) and real-hardware timing should still be checked in MAME or on hardware.

`python3 tests/coco3/test_fastsim.py` runs every 6809 instruction with random operands in both and compares them. It needs no build and no game. It found two mistakes in the MC6809 package that `coco3sim.py` uses (`SEX` of a negative number, and `S` in `PSHU`/`PULU`); the C one is right in both.

`make -f Makefile.coco3 test` uses the headless CPU emulator. Use separate `BUILD` directories or clean when changing flags. See [C64 SID driver notes](tools/coco3/C64_SID_DRIVER.md) and [BUILD_PLAN.md](BUILD_PLAN.md) for remaining compile, audio and gameplay checks.

## Milestone programs

**To build disks for a game, follow [BUILD.md](BUILD.md).**

Needs [CMOC](http://perso.b2b2c.ca/~sarrazip/dev/cmoc.html) 0.1.102 with [our patch](tools/coco3/cmoc/README.md), [lwtools](https://www.lwtools.ca/) and Python 3.

    make -f Makefile.coco3          # builds M0, M2, M3 and M4 milestone programs
    make -f Makefile.coco3 test     # runs it in the headless harness (pip install MC6809 Pillow)

On a 512K CoCo 3 or an emulator, mount `M0.DSK` and type `LOADM"SPUTM":EXEC`. You should see 16 colour bars, a white-framed box with all 16 palette colours drawn by a banked code module, and a yellow marker sliding along the bottom, driven by the 60 Hz vsync interrupt.

Without a disk controller ROM, `python3 tools/coco3/mkcas.py build/coco3/m0/SPUTM.BIN SPUTM.CAS` makes a cassette image to load with `CLOADM:EXEC`; `tools/coco3/mame_cas_test.lua` runs that in MAME and saves a snapshot.

The disk images are JVC format with a 2-byte header (18 sectors per track, 2 sides). Side 0 carries a normal Disk BASIC file system.
