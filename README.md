# SPUTM-CoCo - Graphic Adventure Engine for the Tandy Color Computer 3

SPUTM-CoCo is a port of [MEGASPUTM](https://codeberg.org/kibo/megasputm) by kibo to the Tandy Color Computer 3 with 512K RAM. It is a snapshot of upstream's main branch, imported here in commit f9e1694 (upstream main was at 12e1ad5 from 27 September 2026 at the time), and diverges from there. The goal is to play the English Amiga versions of Zak McKracken and Maniac Mansion from 80-track double-sided floppy disk images (40-track with `DISK_TRACKS=40`), using the player's own original disks. Maniac Mansion support comes from upstream's `1.x-mm` branch; one source tree builds either game (`GAME=zak` or `GAME=mm`).

**Status:** playable Zak and Maniac Mansion builds exist; full playthroughs remain open. Both games share the engine in `src/`, with common function bodies consolidated and explicit game-specific compatibility branches. Interruptible drawing, xSID driver optimisations and PCjr playback on GMC/SSC are implemented. Current gameplay, audio continuity and FPS still need validation.

See [BUILD_PLAN.md](BUILD_PLAN.md) for the reconciled porting plan, sound roadmap and the list of remaining gaps. MAME results below are historical; no emulator was run for this documentation update.

### Building (CoCo 3)

**To build disks for a game, follow [BUILD.md](BUILD.md).**

Needs [CMOC](http://perso.b2b2c.ca/~sarrazip/dev/cmoc.html) 0.1.102 with [our patch](tools/coco3/cmoc/README.md), [lwtools](https://www.lwtools.ca/) and Python 3.

    make -f Makefile.coco3          # builds M0, M2, M3 and M4 milestone programs
    make -f Makefile.coco3 test     # runs it in the headless harness (pip install MC6809 Pillow)

On a 512K CoCo 3 or an emulator, mount `M0.DSK` and type `LOADM"SPUTM":EXEC`. You should see 16 colour bars, a white-framed box with all 16 palette colours drawn by a banked code module, and a yellow marker sliding along the bottom, driven by the 60 Hz vsync interrupt.

Without a disk controller ROM, `python3 tools/coco3/mkcas.py build/coco3/m0/SPUTM.BIN SPUTM.CAS` makes a cassette image to load with `CLOADM:EXEC`; `tools/coco3/mame_cas_test.lua` runs that in MAME and saves a snapshot.

The disk images are JVC format with a 2-byte header (18 sectors per track, 2 sides). Side 0 carries a normal Disk BASIC file system.

### Game data (M1)

`tools/coco3/gameconv.py` converts your own English Amiga disks of either game (it tells them apart by disk 1):

    python3 tools/coco3/gameconv.py extract DISK1.ADF DISK2.ADF gamedata

It checks every room file against the sizes and checksums MEGASPUTM uses (Zak from upstream's main branch, Maniac Mansion from `1.x-mm`), removes the XOR obfuscation, strips the Amiga sound resources, and reports how many 40-track double-sided disks the data needs. Stray index entries (pointing into another resource or past the end of a file) are reported as notes and left alone. If one room of your dump is patched (same size, different checksum), name it with `--accept-mismatch ROOM`; it is still structure-checked and listed in `manifest.json`. No game data is included in this repository.

| | Amiga data | without sounds | 40-track DS disks |
|---|---|---|---|
| Zak McKracken | 1,403,661 bytes | 883,679 bytes | 3 |
| Maniac Mansion | 829,339 bytes | 554,010 bytes | 2 |

### CPU and build options

One build runs on either CPU: at start-up the programs check whether the CoCo 3 has a Hitachi HD6309 (`$10 $4F` is CLRD on a 6309 and CLRA on a 6809). On a 6309 they switch it to native mode, where most instructions take fewer cycles, and the assembly takes its 6309 paths: block moves (TFM) and 32-bit loads for room decoding, strip and mask copies and the screen copy. Floppy reads drop back to 6809 mode for each sector, since the halted transfer is timed for it. On a 6809 everything runs as 6809 code. The C is 6809 code either way (CMOC has no 6309 code generator). In MAME, from the same disks, Zak's intro reaches his bedroom about 15% sooner on the 6309 (`coco3h`) than on the 6809 (`coco3`), and loading, decoding and scrolling every room takes 483 s instead of 615 s, every room matching the reference on both.

    make -f Makefile.coco3 ... SUPERSPRITE_VM=0  # leave out SuperSprite FM+ music (default 1)
    make -f Makefile.coco3 ... SSC_MUSIC=1       # also play music on a Speech/Sound Cartridge (default 0)
    make -f Makefile.coco3 ... SOUND_EFFECTS=0   # music only: no sound effects on the game disks (default 1)
    make -f Makefile.coco3 ... DISK_TRACKS=40    # 40-track game disks (default 80)
    make -f Makefile.coco3 ... CHARGEN=c64.rom   # the font from your own Commodore character ROM

Run `make -f Makefile.coco3 clean` after changing it. `make test` runs the 6809 paths (the headless harness emulates a 6809); the 6309 paths are checked in MAME's `coco3h` (`tools/coco3/mame_m4_test.lua` compares every room's picture with the reference).

### Game disks (M3)

`tools/coco3/mkgamedisks.py` packs the converted rooms onto 80-track double-sided disks (with every sound: Zak 3, Maniac Mansion 2; 40-track: Zak 5, Maniac Mansion 3). Each game's opening (intro, title music, first room) goes first on disk 1, so it plays without a disk swap, and every costume and script is copied onto every disk (`SHARE=1`, the default), so only a room on another disk ever asks for a swap; and rooms are laid out in walking order (a breadth-first walk over the exits found in each room's scripts, from where play starts), so rooms you walk between share a disk: with every sound, 25 of Zak's 80 exits and 26 of Maniac Mansion's 124 lead to another disk, against 41 and 45 in file order (`--file-order`); music only, 4 for Zak and none for Maniac Mansion, which fits on one disk. In MAME use 80-track drives: `-ext:fdc:wd17xx:0 525qd` (or `-ext:multi:slot4:wd17xx:0 525qd` with a Multi-Pak). The boot disk keeps a small Disk BASIC file system for the engine; everything else is raw sectors with a label and a directory of every room (disk, sector, length, checksum). The engine reads them itself, without Disk BASIC (`src/platform/coco3/fdc_asm.asm`), a track per disk revolution, and asks for the next disk when a room is on another one.

    python3 tools/coco3/gameconv.py extract DISK1.ADF DISK2.ADF gamedata
    make -f Makefile.coco3 m3disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

`build/coco3/m3/zak/ZAK1.DSK` (and the rest of the set) then checks every room: `LOADM"SPUTM":EXEC`. In MAME all of Maniac Mansion loads in 87 s and Zak in 124 s, checksums matching; `tools/coco3/mame_m3_test.lua` runs it, swapping disks when asked.

### Room viewer (M4)

`src/platform/coco3/room_asm.asm` decodes a room's picture (column-wise RLE, 16 colours) into 8-pixel strips in its own memory blocks, decodes its mask, draws object images over it, copies the visible 320 pixels to the screen and draws text in an 8x8 font (`font_data.asm`, made by `tools/coco3/mkfont.py` from Daniel Hepper's public domain font8x8). `tools/coco3/roomgfx.py` is the reference: it decodes the same way in Python and renders rooms to PNG.

    make -f Makefile.coco3 m4disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

`build/coco3/m4/zak/ZAK1.DSK`: `LOADM"SPUTM":EXEC`, then `,` and `.` scroll, SPACE and P change room, O shows objects, M the mask, A runs through every room. In MAME the slideshow shows all 59 Zak rooms and 53 Maniac Mansion rooms with every room's picture matching the reference byte for byte (`tools/coco3/mame_m4_test.lua`). Objects are all drawn at once here; the game draws only those whose state says so once scripts run (M5). Decoding takes about 1.1 s for a 320-pixel room and 3.5 s for the widest (960 pixels); that is for the speed pass (M8).

### The engine (M5)

MEGASPUTM's own logic files (vm, script, resource, actor, walk_box, inventory, ui_strings) compile under CMOC and run on the CoCo: one set in `src/` for both games, `GAME_MM` switching the parts that differ (Maniac Mansion's came from upstream's 1.x-mm branch; `tools/coco3/mergegame.py` made the merge). `tools/coco3/banklink.py` links them with the CoCo platform layer into fixed code and 16K banks that take turns at $2000-$5FFF (see Code banks below); `gfx_coco.c`, `diskio_coco.c` and `engine_coco.c` connect the engine's graphics, disk and timer calls to the M3 and M4 code. Sound is connected through `sound_coco.c`; bank 4 contains sound, utilities and startup/allocator code. Link-map checks enforce section bounds.

    make -f Makefile.coco3 m5disks GAME=zak GAMEDATA=gamedata     # or GAME=mm

Boot `build/coco3/m5/zak/ZAK1.DSK` (or `mm/MM1.DSK`) with `DOS` (Disk BASIC 1.0 has no such command: `LOADM"SPUTM":EXEC` works too). In MAME, Zak plays its intro (the Lucasfilm logo, the title, the dream, the credits) through to his apartment; Maniac Mansion shows the kid selection and, once two kids and START are clicked, its intro through to the sidewalk in front of the mansion, with the verbs up. `tools/coco3/mame_m5_test.lua` runs either game and logs each room change; `tools/coco3/simengine.py` runs the engine in the headless harness.

Rooms scroll with the GIME's hardware scrolling. The screens use its 256-byte virtual line (HVEN), so each row is 512 pixels wide and 320 of them show from the horizontal offset. A screen's play area holds a window of 64 room strips. While the view stays inside that window, scrolling only changes the offset at the next flip and copies in the strips that come into view; objects drawn the same way as before aren't copied again. A room up to 512 pixels wide never leaves its window. In a wider one (up to 960 pixels), the window moves, with one full redraw, when the view reaches its edge. The text rows don't scroll: a GIME timer interrupt sets the offset at the picture's top line and resets it below the picture (`SPLIT_SCROLL`, on by default; with `SPLIT_SCROLL=0` the text is moved along its row instead). With the split, a one-strip pan step (8 pixels) is shown as two halves: the new screen goes up 4 pixels short of its place (the offset's finest step) and moves the rest half an update later. In MAME, the copy this avoids takes about 150 ms on a 6809, once for each screen at every scroll step. The screens take 7 blocks each (51,200 bytes, up from 32,000); the resource cache gave up 40K for them, and has a nominal 92 KiB without xSID or 76 KiB with it, less active sound reservations. On a CoCo 3 with a 1MB or 2MB RAM expansion, the engine finds the extra memory at start-up and uses all of it as resource cache too, up to 1.5MB more. In MAME, `-ramsize 2M` is detected as 192 extra blocks.

### Code banks

A call within a bank, or into fixed code, is direct. A call into another bank goes through a thunk that switches the MMU there and back (`banklink.py`), so files that call each other often should share a bank.

Loom, Indy 3 and Monkey Island share one layout, in the block above `E_C` in `Makefile.coco3`:

| Bank | What it holds |
|---|---|
| 0 | the VM, the object table, actor masking, v3 effects |
| 1 | the script interpreter |
| 2 | actors, resources, inventory |
| 3 | graphics and object drawing |
| 4 | sound, background repair, text, loading, v3 saves, Loom's picture verbs |
| 6 | walking, disks, heap, room loading |

A file that only some games have goes at the end of its bank. Keep it that way: move a file for all three, not for one.

Zak and MM share their own, older layout (the other `E_BANKn` lines): VM; scripts, walk boxes and inventory; actors, resources and disks; graphics; video, sound and utilities.

For the exact lists of one game:

    make -s -f Makefile.coco3 GAME=indy3 --eval 'pb: ; @$(foreach n,0 1 2 3 4 5 6,echo $n: $(notdir $(E_BANK$n));)' pb

Every build prints the free bytes in each bank, and `check_banks` and `check_calls` (part of the build) look for bank-switching mistakes.

### Actors (M6)

`src/platform/coco3/actor_asm.asm` draws each actor into a canvas of a byte per pixel (the costume's cels decoded, mirrored when the actor faces left, coloured through the actor's palette), clears the pixels that the view mask covers (the room's mask with each drawn object's mask over it), and puts it on the screen over the background and objects. The play area is drawn on the hidden one of two screens and the screens are swapped at vsync, so actors don't flicker; each screen only redraws where its actors were, unless the background changed. In MAME, Zak wakes up, walks to his desk and, when clicked about, to the bed (behind it), the door and back; Maniac Mansion's kids stand on the sidewalk after its intro. Drawing actors slows the intro down noticeably; making it fast is the speed pass (M8).

### Playing (M7, in progress)

- The cursor (MEGASPUTM's crosshair) is drawn in software from the engine's main loop and hidden in cutscenes.
- Saved games are ordinary files (`ZAK01.SAV`, `MANIAC01.SAV` and so on) on any `DSKINI`-formatted RS-DOS disk, in drive 0 or 1; see BUILD.md, Saving. Press 5 (F5; in Zak and Maniac Mansion the digit keys are the function keys) for the game's save screen; in Loom and Indy 3 press F1, restart is F2, help is CTRL and the digit keys type digits. In all four games "." skips the line being spoken and ";" and "," make text faster and slower. Either joystick button clicks in Loom; in the other games the second button is the override (skip cutscene) key, like BREAK; the engine asks for the save disk, then for the game disk again when it needs one. In MAME, Zak saves and loads a game this way and Maniac Mansion saves one.
- Zak's flashlight shows a 48 x 32 window of the dark room around the cursor.
- Inventory objects have a 16K heap of their own, as on the MEGA65.
- Memory: Disk BASIC is gone once the loader hands over (the engine never returns to it), so all 512K is the engine's. The resource heap is 64K, the size MEGASPUTM's 8-bit page index allows; every resource read from disk is also copied into a cache in reusable blocks and tails (nominally 92 KiB without xSID / 76 KiB with it, less active sound reservations; `memmap.h`), so one the heap has dropped comes back without a disk read or a disk swap. Saves are written to their slot as the game produces them, header last. `CACHE=` in `tools/coco3/mame_m5_test.lua` logs hits and disk reads.

- Room changes fade out and in as on the MEGA65: a box closing over the play area and opening on the new room, 20 frames each (Maniac Mansion only fades out, as upstream). Room colour changes (Zak's `roomColor`) set the GIME palette, so on the CoCo they also recolour actors and text drawn in that colour until the next room; Maniac Mansion's per-actor colour copies are remap tables.

- 0 shows the help screen (MEGASPUTM's HELP key): credits and the CoCo's keys; any key goes back to the game.

Historical checks covered every resource and shared disk copy (Zak 744, MM 505, none bad). Full playthroughs and regression checks of the current shared engine remain open.

### Loom, Indy 3 and Monkey Island

> **MT-32 owners:** the Roland music is in separate files that you add before building: Loom's `82.LFL` to `85.LFL`, Monkey Island's `DISK09.LEC`, and Darasco's CD32 port for Indy 3. The Passport sampler takes its MT-32 music from all three. See "Roland MT-32 music" in [BUILD.md](BUILD.md). Without them the disks have no MT-32 music.

`GAME=loom`, `indy3` or `monkey` builds the SCUMM v3/v4 engine. `make -f Makefile.coco3 m5lfldisks GAME=loom V3_GAMEDIR=/path/to/game` builds disks from the game's own `.LFL` files. Loom plays from its title to "The End" in the fast emulator; the other two have not had a full playthrough. Monkey Island (`GAME=monkey`, from `000.LFL`, `DISK01-04.LEC` and `901-904.LFL`) has been played from its title to the start of Part One; [BUILD_PLAN.md](BUILD_PLAN.md) lists the remaining gaps.

#### Passport to Adventure

LucasArts' 1990 sampler (SCUMM v4) is the Monkey Island engine with `PASS=1`, built in a directory of its own (objects aren't rebuilt when the option changes):

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/pass V3_GAMEDIR=/path/to/passport

It takes `000.LFL` and `DISK01.LEC`, unchanged, and the fonts below, and writes three 80-track double-sided disks, `lfl-disk-1.dsk` to `lfl-disk-3.dsk` in `build/pass/m5/monkey`: there is no separate boot disk. The `.LEC` is longer than a 720K disk, so it is cut where each game's rooms begin, one game to a disk (`PASS_SPLIT`): disk 1 is Indiana Jones, disk 2 Loom, disk 3 Monkey Island. Every disk also has the loader and engine, `000.LFL` and the menu's rooms (below `PASS_SHARED`), so **any of the three boots**: put it in drive 0 and type `DOS`. The menu comes up, and the game asks for another disk only when the one you pick is on it ("Insert disk 2 and press a key"), or takes it from a second drive that already holds it. In the headless emulator the loader starts the engine from each disk, and all three demos have been played from the menu to their endings, the credits and the menu again; a game saved, restarted and loaded comes back the same. It hasn't been run on MAME or hardware. Changing rooms takes 5 to 20 seconds of black screen before any time the disk needs. The build needs the sampler's fonts (`901.LFL`, `902.LFL` and `904.LFL`) too.

**Its sound.** The sampler's own AdLib music and effects play on a SuperSprite FM+ or an OPL, and its PCjr sound on the Speech/Sound or Games Master Cartridge. It never had MT-32 music, but each of its 17 tunes is also in one of the full games, so the build can take the Roland versions from those: 12 from Loom, 4 from Indy 3 (Darasco's CD32 port) and one from Monkey Island. Give it all three games' Roland files:

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/pass V3_GAMEDIR=/path/to/passport \
        ROLAND_LOOM=/path/to/loom ROLAND_MONKEY=/path/to/monkey ROLAND_INDY3=/path/to/Indy_Last_crusade_CD32.lha

They are only read; [BUILD.md](BUILD.md) says which files each must have. The sampler's Monkey Island has only two tunes, a fanfare and a sting, and its rooms are silent on any sound card. Its Indiana Jones has music only for the titles and the travel scenes. With an MT-32 the rooms of both get music from the full games, which the original sampler never had: the bar, the streets, the docks, the voodoo lady's and the forest in Monkey Island (with LeChuck's theme when the old pirate says his name) and all but one of Indiana Jones's places. The choices are ours, by ear and by what the full game plays in the same places. The SCUMM Bar's kitchen stays silent, since the music would make the seagull harder to time. With an FM+ beside the MIDI Maestro, the music is the MT-32's and the effects the AdLib's. In the fast emulator every tune sends the MIDI bytes it should and the three demos play to their ends this way; it hasn't been heard on a real MT-32.

**In German.** The build can make a German disk 3 as well, for the menu, its help and Monkey Island, from the German Monkey Island demo's files and a translation you supply: BUILD.md, "A German disk 3".

#### Text

Loom, Indy 3, Monkey Island and the Passport sampler all run in 320x200 with their own fonts (`99.LFL` and `98.LFL`, or `901.LFL` to `904.LFL`): letters of their own widths, speech straight over the picture with no box behind it, each letter outlined or shadowed in black as the game asks, and the picture put back when the speech goes. `tools/coco3/mkcharset.py` packs the fonts; `src/script_v3_font.c` and `v3_font.asm` draw them. The build needs the font files, which come with the game.

### Joystick and mouse

The right port. The games start with the Tandy Color Mouse: the pointer goes where the mouse is. For a joystick press `@`, with the stick at rest: its centre is wherever it rests then, so one that doesn't rest at the middle doesn't creep. `@` again goes back to the mouse. The two can't be told apart by the hardware. The arrow keys move the pointer either way, and it stays where they put it until the mouse moves.

`@` once more, in Loom, Indy 3, Monkey Island and the Passport, is for the mouse through Tandy's Hi-Res Joystick Interface (26-3028). The plain port tells 64 places across the screen; the interface makes a ramp and the time it takes to reach the mouse's voltage tells several hundred. A reading takes up to 7 ms, so one axis is read a frame, while the picture is being drawn: between the interrupts that move the picture under still text (`input_hires.c`). It has been tried in the emulator only, not with the real interface. Sound that comes through the cartridge port shares the port's selector and is cut while the interface is read: every frame while the mouse moves, one in four while it lies still. An MT-32, or anything with its own audio out, is not touched.

### Speed

Measured in the headless emulator (`tools/coco3`), not on hardware or MAME. The games ask for about 10 updates a second.

| Scene | Updates per second |
|---|---|
| Loom, first room, standing | 7.6 |
| Loom, first room, walking | 5.2 |
| Zak, walking | about 6.5 |

Indy 3 is slower (about 1.7 in a hallway when last measured, before the latest changes). Walk box maths, actor scaling counts, mask and copy loops are in assembly. Drawn actor poses are cached (in more of them with over 512K).

### Sound (M9)

Sound needs a cartridge; the CoCo's own 6-bit DAC is not used for it, as mixing and playing samples there costs too much speed. Zak and Maniac Mansion play the DOS version's PCjr sound effects (`PCJRDIR`) on a Games Master Cartridge or the Speech/Sound Cartridge; without `PCJRDIR` they have no effects.

**Loom, Indy 3, Monkey Island and Passport sound effects.** With an FM chip (SuperSprite FM+, or an OPL on the Multi-Pak), the games' own AdLib effects play (`sfx_ovl.c` and `ovl_sfx.asm`, a port of ScummVM's AD player; on the YM2413 approximately, as it has one user instrument). They play beside an MT-32's music too, with both cartridges in a Multi-Pak, as ScummVM can mix the two; only Loom with an MT-32 has none, as its Roland upgrade has its own. Otherwise their PCjr effects play on the Sound/Speech or Games Master Cartridge. The two players are overlays sharing one block (`DRV_SFX.BIN`, `DRV_PCJR.BIN`), and only the one for the hardware found is loaded.

Music plays on a SuperSprite FM+ (YM2413) when one is found at start-up. Without one, the engine looks for a Tandy Speech/Sound Cartridge (in any Multi-Pak slot but the floppy controller's) and plays the DOS version's PCjr three-voice sound on its AY-3-8913 (`SSC=1`, the default; `SSC_SLOT=1`-`4` forces a slot). The cartridge is taken to be **modified for 1.79 MHz**: an unmodified one plays an octave high and may distort. For Zak and Maniac Mansion the PCjr sound comes from the DOS game's files (`PCJRDIR`); Loom and Indy 3 carry it in their own. The Amiga music converted for the AY is off by default (`SSC_MUSIC=0`: square waves don't do it justice). With `SSC_MUSIC=1`, music (eight Zak tracks, two Maniac Mansion tracks) plays on the AY when there is no FM+. `tools/coco3/aymusic.py` follows each Amiga track's note list, finds each instrument's pitch (or treats it as a drum, played as noise), follows its loudness, fits the four Amiga voices onto the AY's three channels and stores the result as a stream of AY register writes (1-26K per track) in the same bank. On the CoCo the music stream runs on the 60 Hz tick and the timer interrupt feeds the cartridge one byte at a time whenever it reports ready, so the CPU never waits for it. Without a cartridge, the game is silent.

The SuperSprite FM+ cartridge (YM2413 FM synthesizer) is used instead when it is fitted: `tools/coco3/fmmusic.py` makes a second version of every track, with each Amiga voice on its own FM channel, each instrument given the built-in YM2413 instrument that fits its sample best (bass, organ, flute, strings, piano, vibraphone and so on) and drums on the YM2413's drum kit. The CoCo finds the SuperSprite at start-up (its YM2149 reads back what is written to it) and writes the YM2413 directly from the 60 Hz tick. Both cartridges use $FF7C-$FF7E in their usual jumper setting, so only one can be fitted; the SuperSprite must be in its native ($FF7x) setting.

    python3 tools/coco3/gameconv.py extract DISK1.ADF DISK2.ADF gamefull --keep-sounds
    make -f Makefile.coco3 m9 GAME=zak GAMEDATA=gamefull      # or GAME=mm

The M9 test program plays the music tracks. Its disks are `build/coco3/m9/GAME/M9A.DSK` and on, each holding a range of sound ids. Boot one with `RUN"PLAY"`, then point at a cell and click, or press A-Z: green cells are music. BREAK stops it. The game loads each room's sounds with the room.

To hear the music in MAME, see `tools/coco3/mame_music_test.lua`; it runs the demo with a cartridge in a Multi-Pak (`-ext:multi:slot1 ssc` or `ssfm`) and records the result. The Speech/Sound Cartridge needs its ROMs (pic-7040-510.bin and sp0256-al2.bin) in a `coco_ssc` folder on MAME's ROM path; MAME's YM2413 needs `ym2413_instruments.bin` in a `ym2413` folder.

### Current audio and development options

- Zak and Maniac Mansion are built with C64-derived xSID playback by default (`XSID=0` leaves it out, and gives the resource cache 16K more). A SID found at start-up plays the music ahead of the other devices. Supply `C64DISKS="SIDE-A.d64 SIDE-B.d64"`; Zak also needs `C64BOOT=BOOT.d64`. Without disks the build uses a silent stub. Generation needs `py65` opcode metadata, without executing an emulated CPU.
- Zak and Maniac Mansion built with `C64DISKS="SIDE1.d64 SIDE2.d64"` (the two sides of that game's C64 disk) draw the C64 version's characters in place of the DOS ones, at half width, for speed. Leave `C64DISKS` out for the DOS characters. Use a separate `BUILD` directory, or clean, when switching. The game disks carry those costumes' own bytes and the CoCo converts them as they load; characters the C64 version lacks stay as DOS ones, as do Maniac Mansion's plant, flame, car and sparks and its costume 24. 
- `WALK2=1` (the default for Loom, Indy 3 and Monkey Island, so for the Passport sampler too) makes walking actors, and a camera following one, cover two steps each update; `WALK2=0` takes one step, as the original does. It is for playing while updates run at about half the game's rate: the ground is covered at twice the speed, the legs animate as before, so feet slide, and a scripted walk or a script that looks for an actor at an exact spot may behave differently. Use a separate `BUILD` directory, or clean, when switching.
- Loom, Indy 3 and Monkey Island: with a SID (xSID) in Multi-Pak slot 1 and the floppy controller in another, all sound is the PCjr version played on the SID (square waves; the noise voice borrows a free or the quietest voice), ahead of an MT-32, AdLib or GMC. Simulator only so far.
- `PCJRDIR=path` adds resources from your DOS game's directory for the GMC SN76489 or runtime conversion to SSC AY output. The Makefile has no `XSID_MUSIC` or `GMC_MUSIC` switches; `SSC_MUSIC` defaults to 0 and controls the Amiga-derived AY streams.
- `make -f Makefile.coco3 pcjrdemo` builds the standalone player; `tools/coco3/pcjrdemo.py` packs v2/v3/v4 demo resources from your own files. Build support does not establish listening or gameplay validation.
- Other-drive checks, PAL/NTSC handling, expanded RAM and RGB/composite switching exist in the platform. Their hardware behaviour remains part of validation.
- Loom has been played from the title to "The End" by a script in the fast emulator (in Standard mode; with no sound hardware, with a SuperSprite FM+ and with an MT-32), not on hardware or by a person, and not by every optional route. Indy 3 and Monkey Island have not been played to the end. All three are silent without a sound card or cartridge.
- Loom games saved by a build from before 28 December 2026 don't load: a saved game now holds 12 characters, not 10.
- MT-32 set-up: Loom and Monkey Island send a reset and nothing more, as LucasArts' own drivers send no SysEx and play on the factory sounds (every tune starts with all notes off). Indy 3's tracks are iMUSE's, so the MT-32 is set up as iMUSE's driver does: tuning, reverb, voices for each part, the drum map, every patch's bend range and reverb switch, then each part's volume and pan. `tests/coco3/test_mt32_asm.py` checks it all against `rolandsound.py`. Loom's Overture (50K) is written shorter on the disks, with the same notes, to fit.
- Monkey Island with a MIDI Maestro and an MT-32 plays LucasArts' Roland upgrade: put its `DISK09.LEC` beside the game's files and the build adds the 19 tunes to the boot disk. A tune is read from the boot disk when it starts, so keep that disk in the second drive to save swapping. Without `DISK09.LEC` an MT-32 is not used, and the music is the AdLib or PCjr version.
- Monkey Island and the Passport sampler play the game's AdLib music and effects with an FM chip. The two longest tunes (Monkey Island's title for the MT-32 or the AdLib, 21-23K) borrow 8K from the characters, so they start only where no character on screen is in it.
- The Passport sampler has no Roland music, but its tunes are Loom's, Indy 3's and Monkey Island's, so with those games' Roland files the build gives it all 17 (`tools/coco3/passroland.py`; one is a 9-second piece cut out of Monkey Island's title music). They play on the MT-32's factory sounds, but for the eight instruments Indy 3's tunes use, which are set up as iMUSE does. Nine more play in rooms the sampler leaves silent.
- Changing rooms takes about 3 to 16 seconds, most of it the processor's (measured in the fast emulator with a model of the floppy, not on hardware). The game's files are read in runs of up to 18 sectors and kept while a room loads (`v3_lfl_disk.c`, `lfl_copy.asm`). On 80-track disks the head steps at 6 ms a track; if a read fails, the driver goes back to 30 ms for good, for an older drive (`fdc_asm.asm`, `tests/coco3/test_fdc.py`).
- In Indy 3, "i" shows the IQ points.

Drawing now permits interrupts with exact MMU restoration around the IRQ frame hook. Recent text, actor, object, mask and rectangle optimisations have no measured aggregate FPS result. Earlier compile-only integration results predate the latest shared-engine and PCjr changes.

Static tests without an emulator:

```sh
python3 -m unittest discover -s tests/coco3 -p 'test*optimizer.py'
python3 -m unittest discover -s tests/coco3 -p test_engine_map.py
```

### Fast emulator

`tools/coco3/fastsim.py` plays a built game on the PC, with no CoCo, ROMs or MAME. It is the headless harness (`simengine.py`, `coco3sim.py`) with its 6809 and GIME rewritten in C (`fastsim.c`): over 2,400 frames of the Passport's opening it leaves the same RAM and the same cycle count, and takes 0.2 s where the Python one takes 41 s. So a whole game can be played through by a script, again after every change; the Passport's demos were debugged that way.

    GAME=monkey SPUTM_BUILD=build/pass python3 tools/coco3/fastsim.py build/pass/m5/monkey/lfl-disk-*.dsk \
        --run 4800 --click 40,27 --every 500 --run 9000 --sheet indy.png

That starts the sampler, clicks on Indiana Jones and saves a contact sheet with a picture every 500 frames, each with its frame and room number. `SPUTM_BUILD` is the build's `BUILD`, `GAME` its game. The steps (`--run`, `--click`, `--cursor`, `--key`, `--png`, `--every`, `--sheet`, `--save`, `--load`) are done in the order given; `--help` explains them. `--save` keeps the whole machine, code included, so `--load` it into the same build only.

It needs a C compiler (`cc`, or `$CC`; it builds `build/fastsim/fastsim.so` by itself, on Linux or WSL) and `pip install MC6809 Pillow`. From Python, `fastsim.FastEngine` has the same steps as methods, reads and writes the engine's variables by name (`byte`, `put`), stops at any function (`hook`) and tells which code writes to a piece of RAM (`watch`, `writes`).

**[PLAYTESTING.md](PLAYTESTING.md)** tells how a robot plays the games through in it, and how to write a walkthrough for it.

What it isn't: a CoCo. Disks take no time, so rooms load sooner than they would; it has 512K, a 6809 and a silent Speech/Sound Cartridge, and none of the other sound cartridges (`coco3sim.py` has those). Check the result in MAME or on hardware.

`python3 tests/coco3/test_fastsim.py` runs every 6809 instruction with random operands in both and compares them. It needs no build and no game. It found two mistakes in the MC6809 package that `coco3sim.py` uses (`SEX` of a negative number, and `S` in `PSHU`/`PULU`); the C one is right in both.

`make -f Makefile.coco3 test` uses the headless CPU emulator. Use separate `BUILD` directories or clean when changing flags. See [C64 SID driver notes](tools/coco3/C64_SID_DRIVER.md) and [BUILD_PLAN.md](BUILD_PLAN.md) for remaining compile, audio and gameplay checks.

### Layout

- `src/platform/coco3/` - CoCo 3 platform layer (GIME, MMU, vsync timer, video) and the module link script
- `src/platform/coco3/m0/`, `m2/`, `m3/`, `m4/`, `m9/` - milestone test programs
- `tools/coco3/` - disk image builder, map-to-symbols converter, headless CoCo 3 test harness (`fastsim.py`: the fast one, in C)
- `tests/coco3/` - automated checks run by `make -f Makefile.coco3 test`

## Origin and credits

This port began as MEGASPUTM, kibo's GPL-3 SCUMM v2 interpreter for the MEGA65 (a re-implementation of the SPUTM interpreter, similar to ScummVM), and still shares its interpreter core (`src/*.c`). The MEGA65 platform code, setup utility, build files and user guide have been removed from this repository; the original project and its releases are at the MEGA65 filehost (https://files.mega65.org?id=744279a9-7ee4-40c7-b34d-26d4c06d4685). The licence files (`COPYING`, `COPYRIGHT`, `COPYRIGHT.SCUMMVM`) and the MEGASPUTM file headers stay.

Special thanks to the ScummVM Team! MEGASPUTM was made possible thanks to their extensive wiki and codebase, which provided invaluable insights into the details of SCUMM games.

The Indiana Jones and the Last Crusade MT-32 music is Darasco's, from his 2026 homebrew Amiga CD32 port of Indy 3 (https://eab.abime.net/showthread.php?t=124090), which added Roland MT-32 support the 1989 releases never had. `tools/coco3/mkindymt32.py` takes those tracks out of the port, from the `.lha` as downloaded, as LFL data (the music itself is not in this repository); `tools/coco3/build_indy3.sh` does that and builds the disks ([BUILD.md](BUILD.md)). It writes one extra file, `88.LFL`, to put beside the EGA version's files, which stay as they are: the engine plays these tracks only when it finds an MT-32, and the game's own AdLib or PCjr music otherwise. With an MT-32 and no `88.LFL` the music plays on the Sound/Speech Cartridge, from the PCjr version.
