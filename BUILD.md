# Building CoCoSPUTM

This turns **your own copy** of a game into floppy images for a 512K CoCo 3. No game data is in this repository. The steps are for Linux, including Ubuntu under WSL on Windows.

1. [Install the tools](#1-install-the-tools), once
2. [Build a game](#2-build-a-game)
3. [Play it](#3-play-it)

After that: [saving](#4-saving), [MT-32 music](#5-roland-mt-32-music), [options](#6-build-options), [checking a build](#7-checking-a-build), [when a build fails](#8-when-a-build-fails).

## 1. Install the tools

| Tool | Version used | For |
|---|---|---|
| GNU make, gcc, g++, bison, flex | any recent | building the two tools below |
| [lwtools](https://www.lwtools.ca/) | 4.25 | assembler and linker |
| [CMOC](http://perso.b2b2c.ca/~sarrazip/dev/cmoc.html) | 0.1.103, **patched** | C compiler |
| Python 3 | 3.13 | the build and disk tools |

On Ubuntu:

    sudo apt install git build-essential bison flex python3 python3-pip
    git clone https://github.com/dan-pi/sputm-coco
    cd sputm-coco

Run every command below from there, but for the two tools' own builds.

### lwtools

Download the source from the lwtools site, then:

    tar xzf lwtools-4.25.tar.gz
    cd lwtools-4.25
    make
    sudo make install

### CMOC, with the patch

Unpatched CMOC 0.1.103 drops some array index loads, and the
engine does not run. Download the 0.1.103 source, then:

    tar xzf cmoc-0.1.103.tar.gz
    cd cmoc-0.1.103
    patch -p1 < /path/to/sputm-coco/tools/coco3/cmoc/dropped-index-load.patch
    ./configure
    make
    sudo make install

Details are in [tools/coco3/cmoc/README.md](tools/coco3/cmoc/README.md). The
build stops with an error if the compiler was not patched.

Check that both are found:

    cmoc --version      # cmoc 0.1.103
    lwasm --version     # lwasm from lwtools 4.25

The Makefile finds CMOC's libraries next to the `cmoc` it runs
(`../share/cmoc/lib`). If yours are elsewhere, add `CMOC_LIB=/path/to/lib`.

### Optional Python packages

| Package | Needed for |
|---|---|
| `py65` | a build with `C64DISKS` (C64 characters and SID music) |
| `MC6809`, `Pillow` | the tests and the headless emulators |

Ubuntu 23.04 and later (and Debian 12) keep pip out of the system's own Python:
it stops with `externally-managed-environment`. So give these packages a
directory of their own, a virtual environment:

    sudo apt install python3-venv
    python3 -m venv ~/coco-python
    . ~/coco-python/bin/activate
    pip install py65 MC6809 Pillow

Run the `activate` line again in each new terminal before you build. The builds
that need none of these packages work without all this.

## 2. Build a game

> **Have an MT-32?** Its music is in extra files that you add **before** you build Loom, Indy 3, Monkey Island or Passport: see [section 5](#5-roland-mt-32-music) first. Without them the disks work, but have no MT-32 music.

Put the game's files in a folder outside the repository. They are only read. Quote paths that have spaces. In WSL, `C:\Users\me\Downloads` is `/mnt/c/Users/me/Downloads`.

| Game | Version | Files in the folder |
|---|---|---|
| Maniac Mansion, Zak McKracken | enhanced PC version (EGA, 1988) | `00.LFL`, `01.LFL` and all the other `NN.LFL`; `MANIAC.EXE` or `ZAK.EXE` for the letters |
| Loom | PC EGA floppies | the same, with its font `99.LFL` |
| Indiana Jones and the Last Crusade | PC EGA floppies | the same, with its fonts `98.LFL` and `99.LFL` |
| The Secret of Monkey Island | PC EGA floppies | `000.LFL`, `DISK01.LEC` to `DISK04.LEC`, `901.LFL` to `904.LFL` |
| Passport to Adventure | PC sampler, 1990 | `000.LFL`, `DISK01.LEC`, `901.LFL`, `902.LFL`, `904.LFL` |

If the game came on several disks, copy the files of all of them into the one folder.

Each game has its own `BUILD` directory, as below. Things already built are not built again when you change an option, so after a change use a new directory, or delete the old one.

### Loom

    make -f Makefile.coco3 m5lfldisks GAME=loom BUILD=build/loom V3_GAMEDIR=/path/to/loom

### Indiana Jones and the Last Crusade

    make -f Makefile.coco3 m5lfldisks GAME=indy3 BUILD=build/indy3 V3_GAMEDIR=/path/to/indy3

With MT-32 music, use `build_indy3.sh` instead (section 5).

### The Secret of Monkey Island

    make -f Makefile.coco3 m5lfldisks GAME=monkey BUILD=build/monkey V3_GAMEDIR=/path/to/monkey

### Maniac Mansion

Convert the files first, once; then build:

    python3 tools/coco3/gameconv.py dos /path/to/maniac build/mmdata
    make -f Makefile.coco3 m5disks GAME=mm BUILD=build/mm GAMEDATA=build/mmdata PCJRDIR=/path/to/maniac

Maniac Mansion as sold on GOG and Steam has a crack that spoils its keypads. The converter mends it, and says so.

### Zak McKracken

    python3 tools/coco3/gameconv.py dos /path/to/zak build/zakdata
    make -f Makefile.coco3 m5disks GAME=zak BUILD=build/zak GAMEDATA=build/zakdata PCJRDIR=/path/to/zak

For both: `PCJRDIR` is the same folder again, for the sound and the game's own lettering, which is in its `.EXE`. Without the `.EXE` you get our lettering. The first PC versions (not "enhanced") are another format and are refused. If you also own the C64 version, add:

| Add | Gives |
|---|---|
| `C64DISKS="SIDE1.d64 SIDE2.d64"` | the C64 characters, and SID music for an xSID (for Zak, pass the two raw data sides: Disk 2 Side A with `$0A31` and Disk 2 Side B with `$0132`) |
| `C64BOOT=BOOT.d64` | Zak only: Disk 1 Side A (`Boot`), its C64 sound driver disk. Without it, Zak is built with no SID music |

### Passport to Adventure

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/pass V3_GAMEDIR=/path/to/passport

It makes three disks: 1 is Indiana Jones, 2 Loom, 3 Monkey Island. Any of them boots.

**A German disk 3.** With the German Monkey Island demo's files (`000.LFL`,
`DISK01.LEC`, `901.LFL`, `902.LFL`, `904.LFL`) and a text file with the rest of
the German lines (`tools/coco3/passgerman.py` describes it; the lines are the
game's, so none is in this repository):

    python3 tools/coco3/passgerman.py /path/to/passport /path/to/german-demo german.txt build/german
    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/passde \
        V3_GAMEDIR=build/german/english PASS_GERMAN=build/german/german

This makes `lfl-disk-3-german.dsk` too. Boot from it and the menu, its help and
Monkey Island are in German; Indiana Jones and Loom stay in English, but for
Indy's replies that Monkey Island shares ("Das geht nicht auf."). Put in for
disk 3 after booting from disk 1, it gives Monkey Island in German with the
verbs in English. All four disks go together: they don't mix with a set built
without `PASS_GERMAN`.

## 3. Play it

| Game | Boot disk | Other disks |
|---|---|---|
| Loom, Indy 3, Monkey | `build/GAME/m5/GAME/lfl-boot.dsk` | `lfl-data-*.dsk` beside it |
| Passport (`GAME=monkey PASS=1`) | `BUILD/m5/monkey/lfl-disk-1.dsk` (any of the three boots) | `lfl-disk-2.dsk`, `lfl-disk-3.dsk` |
| Zak | `build/zak/m5/zak/ZAK1.DSK` | `ZAK2.DSK` and on, `ZAKSAVE.DSK` |
| Maniac Mansion | `build/mm/m5/mm/MM1.DSK` | `MM2.DSK` and on, `MMSAVE.DSK` |

The images are 80-track, double-sided. For 40-track drives add
`DISK_TRACKS=40`.

Every build also writes a blank save disk beside them (`ZAKSAVE.DSK`,
`MMSAVE.DSK`, `LOOMSAVE.DSK`, `INDYSAVE.DSK`, `MONKSAVE.DSK`, or
`PASSSAVE.DSK` for the Passport): an ordinary empty RS-DOS disk. A later build
into the same directory keeps it, with your saved games.

On the CoCo 3, or in an emulator, put the boot disk in drive 0 and type:

    DOS

(The loader is on the boot disk's track 34. Disk BASIC 1.0 has no `DOS`
command; `LOADM"ZAK":EXEC`, `LOADM"MM":EXEC`, `LOADM"LOOM":EXEC`, `LOADM"INDY3":EXEC`, `LOADM"MONKEY":EXEC`, or `LOADM"PASS":EXEC` starts the game there.)

In MAME (512K CoCo 3 with an 80-track drive; use `coco3h` instead of `coco3` for a Hitachi 6309):

    mame coco3 -ramsize 512K -ext fdc -ext:fdc:wd17xx:0 525qd -flop1 /path/to/boot.dsk

Add a second drive for data or save disks with `-ext:fdc:wd17xx:1 525qd -flop2 /path/to/other.dsk`.

To use a sound or MIDI cartridge alongside the floppy controller, attach a Multi-Pak Interface (`-ext multi`, with the FDC in `slot4`) and pick the hardware in `slot1`–`slot3`:

    # SuperSprite FM+ (YM2413) + Speech/Sound Cartridge + CoCo MIDI PAK (MT-32 / Munt)
    mame coco3h -ramsize 512K -ext multi \
        -ext:multi:slot1 ssfm \
        -ext:multi:slot2 ssc \
        -ext:multi:slot3 midi -midiout2 "MT-32 Synth Emulator" \
        -ext:multi:slot4 fdc \
        -ext:multi:slot4:fdc:wd17xx:0 525qd -flop1 /path/to/lfl-boot.dsk \
        -ext:multi:slot4:fdc:wd17xx:1 525qd -flop2 /path/to/lfl-data-02.dsk -ui_active

With Roland MT-32, using two drives and keeping Disk 1 (`lfl-boot.dsk`) in drive 0 (`-flop1`) is preferable: all Roland tunes live on Disk 1, so only data disks (`lfl-data-02.dsk` on) need to be swapped in drive 1 (`-flop2`).

Other Multi-Pak sound/input options (replace or combine in `slot1`–`slot3`):

| MAME option | Hardware |
|---|---|
| `-ext:multi:slot1 ssfm` | 6x09 SuperSprite FM+ (AdLib / YM2413 music and SFX) |
| `-ext:multi:slot2 ssc` | CoCo Speech/Sound Cartridge (PCjr/Tandy sound) |
| `-ext:multi:slot1 gmc` | CoCo Games Master Cartridge (PCjr/Tandy sound) |
| `-ext:multi:slot1 xsid` | CoCo X-SID (C64 SID music and PCjr sound) |
| `-ext:multi:slot3 midi -midiout2 <device>` | CoCo MIDI PAK (`midiout2` = MIDI OUT; `midiout1` = MIDI THRU; run `mame -listmidi`) |
| `-ext:multi:slot3 max` | CoCo Max HI-RES input module |

For mouse input in MAME:

- **Joystick** (default at boot): works out of the box when **Right Controller Port (P1)** is set to **Joystick** (`:ctrl_sel` `value="1"`).
- **Tandy Color Mouse:** add `-mouse -adstick_device mouse` (on Windows trackpads, also `-mouseprovider win32`), then press `@` (`[` in MAME's emulated keyboard) once in-game.
- **Tandy Hi-Res Joystick Interface (26-3028):** add `-mouse -adstick_device mouse` (and enable MAME's **Hi-Res Joystick Interfaces** in Machine Configuration if needed), then press `@` twice in-game to switch to Hi-Res mode and move the pointer to all four edges once to calibrate.

> **Tip (headless/WSLg MAME):** If you cannot open MAME's Tab menu, use `-cfg_directory` with a `coco3h.cfg` setting `:ctrl_sel` (`1` = Joystick, `0` = Unconnected) and `:screen_config` (`1` = RGB).

The engine asks when it wants another disk, including the save disk.

To see a build run without MAME, or script a play-through:

    GAME=monkey SPUTM_BUILD=build/pass python3 tools/coco3/fastsim.py build/pass/m5/monkey/lfl-disk-*.dsk --run 4800 --png menu.png

See "Fast emulator" in [TECHNICAL.md](TECHNICAL.md).

### The pointer and the keys

| Game | Keys |
|---|---|
| Zak, Maniac Mansion | F1 (or 0) help, F2 (or 5) opens the save screen, CLEAR/Home (or 8) restarts, CTRL clicks |
| Loom, Indy 3 | F1 help, F2 opens the save screen, CTRL restarts |
| Monkey Island | F1 help, F2: then S save, L load, R restart; slots 1-9 |

Every game starts with a joystick in the right port (leave the stick at rest on
startup so its centre is learnt). `@` cycles to the Tandy Color Mouse, then
the mouse through Tandy's Hi-Res Joystick Interface (26-3028, in the right port
and the cassette port; v3/v4 only), and back to
joystick. In mouse or Hi-Res mode, move the mouse to all four edges once: that
is how its range is learnt. If the pointer doesn't follow, press `@` again.

In the Passport F1 is the sampler's own help (the "F1 for help" of its
selection screen; in a game, pages about that game), and / the CoCo's keys.

Loading a saved game starts its music again, from the beginning of the tune.
Saves made by earlier builds still load, but for Loom's from before 28 December 2026.

## 4. Saving

Saved games are ordinary files on an ordinary RS-DOS (Disk BASIC) disk. Use
the blank image above, or any disk you have formatted with `DSKINI`. One disk
can hold the saves of every game, along with your own files. `DIR` shows
`ZAK01.SAV`, `MANIAC01.SAV`, `LOOM01.SAV`, `INDY01.SAV`, `MONKEY01.SAV` or
`PASSPT01.SAV`; the number is the slot. Indy 3 also keeps its series IQ in
`INDY13.SAV`. Each file is as long as the game needs, and takes whole
granules (2,304 bytes).

Saving over a slot writes the new file first and frees the old one afterwards,
so the disk needs free granules for both; otherwise you get "Save disk full"
and the old save stays. A disk whose file system does not check out, or one of
the game disks, is not written to: the engine asks for another. Save disks
made by earlier builds (raw sectors), and the saves on them, can no longer be
read. Delete an old `*SAVE.DSK` so that the build writes a new one.

The disk is 35 tracks, side 0, and may be in drive 0 or 1. The drive is not
double-stepped. With the normal 80-track build use a 3.5" drive or a disk
formatted in the same 80-track drive, or a disk image (CoCoSDC, emulator). A
disk formatted in a 35 or 40-track 5.25" drive cannot be read in an 80-track
one. With `DISK_TRACKS=40` a 40-track drive reads it directly.

## 5. Roland MT-32 music

> **Have an MT-32? Read this before you build Loom, Indy 3, Monkey Island or the Passport sampler.**
> Their MT-32 music is **not** in the games themselves. Without the extra files
> below the disks build and play normally, but **have no MT-32 music**. The
> build ends with `MT-32 music: yes`, or a boxed `NO MT-32 MUSIC` notice that
> names what is missing.

| Game | Files to add | Where they come from |
|---|---|---|
| Loom | `82.LFL`, `83.LFL`, `84.LFL`, `85.LFL` | LucasArts' Loom Roland upgrade: copy all four in beside the game's files |
| Indy 3 | `88.LFL`, made for you by `build_indy3.sh` | Darasco's 2026 CD32 port, `Indy_Last_crusade_CD32.lha` (below) |
| Monkey Island | `DISK09.LEC` | LucasArts' Monkey Island Roland upgrade: copy it in beside the game's files (`unzip Monkeyup.exe` if you have that) |
| Passport to Adventure | all three of the above, from the full games | it had none of its own, but each of its 17 tunes is one of theirs (below) |

**Passport to Adventure**: tell `make` where the full games' files are. Nothing
is copied into the sampler's folder, and your files are only read:

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/pass \
        V3_GAMEDIR=/path/to/passport \
        ROLAND_LOOM=/path/to/loom ROLAND_MONKEY=/path/to/monkey \
        ROLAND_INDY3=/path/to/Indy_Last_crusade_CD32.lha

`ROLAND_LOOM` is a folder with Loom's `00.LFL` and `82.LFL` to `85.LFL`,
`ROLAND_MONKEY` one with Monkey Island's `000.LFL` and `DISK09.LEC`, and
`ROLAND_INDY3` Darasco's port or a folder with the `88.LFL` made from it. It
needs all three; with none of them the disks have no MT-32 music.

**Indy 3** never had MT-32 music on the PC. Darasco's port
(https://eab.abime.net/showthread.php?t=124090) does, and one command takes it
out and builds the disks:

    sudo apt install lhasa          # opens the .lha
    tools/coco3/build_indy3.sh /path/to/indy3 /path/to/Indy_Last_crusade_CD32.lha

Your files are only read; the disks are in `build/indy3/m5/indy3`. Instead of
the `.lha` you can give the `indy_cd32.iso` in it, or a directory with its
`monkey2.000` and `monkey2.001`. Leave it out for the plain game. `BUILD=` and
the options in section 6 can follow. The music is Darasco's: keep the disks to
yourself.

The MT-32 is played through a MIDI Maestro, found at start-up. Other machines
play the AdLib or PCjr music from the same disks. With a SuperSprite FM+ in the
Multi-Pak as well, the music is the MT-32's and the sound effects the AdLib's
(but in Loom, whose upgrade has its own).

## 6. Build options

Add these to the `make` command.

| Option | Default | Effect |
|---|---|---|
| `DISK_TRACKS=40` | 80 | 40-track disks |
| `SD=1` | 0 | pack the entire game into one CoCoSDC LBA `.DSK` image (`<GAME>_SD.DSK` or `lfl-sd.dsk`) |
| `WALK2=0` or `1` | 1 for Loom, Indy 3 and Monkey | two walking steps per update |
| `SUPERSPRITE_VM=0` | 1 | leave out SuperSprite FM+ music |
| `SSC=0` | 1 | do not use a Speech/Sound Cartridge |
| `GMC=0` | 1 | do not use a Games Master Cartridge |
| `XSID=0` | 1 (Zak and MM) | leave out SID music, giving 16K more cache |
| `SOUND_EFFECTS=0` | 1 | music only |
| `CHARGEN=c64.rom` | none | Zak and MM: letters from your Commodore character ROM |
| `FONT_EXE=` | the `.EXE` in `PCJRDIR` | Zak and MM: left empty, our own letters |
| `PERF_STATS=1` | 0 | debug build that shows timing on screen |
| `DBG_HUD=1` | 0 | debug build that shows room (`R`), camera (`C`), `scr_xoff_a` (`X`), `split_hoff` (`H`), and frame (`F`) on row 24 |

## 7. Checking a build

A good build ends with the disk images and prints, on the way:

    0 reference(s) into a bank that isn't the caller's

It also prints the free bytes in fixed memory and in each code bank. The
build fails if any section is too big.

Tests:

    make -f Makefile.coco3 test                  # headless emulator checks
    python3 tests/coco3/test_engine_map.py       # memory layout rules

## 8. When a build fails

| Message | Cause |
|---|---|
| `cmoc: command not found` | CMOC is not on your `PATH` |
| `NO MT-32 MUSIC on these disks` | not a failure: the Roland files are not in the game directory (section 5) |
| `check_lostb.py` reports a dropped load | CMOC was built without the patch |
| `set V3_GAMEDIR ...` or `set GAMEDATA ...` | the game directory was not given |
| `has neither 901.LFL to 904.LFL nor 99.LFL` | the game's font files are missing from the directory |
| `no `lha` command` | `sudo apt install lhasa`, or give the `.iso` |
| `... are required` or `00.LFL is required` | a game file is missing from the directory |
| `No module named 'py65'` | `C64DISKS` needs `py65` (section 1, Optional Python packages) |
| odd crashes after changing a flag | old objects: use a new `BUILD` directory, or clean |

## 9. PCjr Jukebox for the CoCo 2

The jukebox is a standalone machine-language player for a **64 KB CoCo 2** with Disk Extended Color BASIC, a 40-track drive, and a supported sound cartridge. It runs at normal CPU speed. The player measures vertical sync to keep the same music tempo on PAL and NTSC. The CoCo 3 game engine and its 512 KB requirement do not apply to the jukebox.

### Build the disk

Install `make`, lwtools, and Python 3. The builder reads the PCjr/Tandy resources from your own DOS game files. Pass the enhanced PC directories for Maniac Mansion and Zak, the PC EGA floppy directories for Loom and Indy 3, and the PC EGA Monkey Island `DISK01.LEC` file. The input directories can be anywhere outside the source tree.

```sh
tools/coco3/build_pcjr_jukebox.sh build/PCJR-JUKEBOX.DSK \
    /path/to/maniac /path/to/zak /path/to/loom /path/to/indy3 \
    /path/to/monkey/DISK01.LEC
```

The optional final argument is the minimum track length in seconds and defaults to 30. Raising it keeps fewer tracks if the result exceeds the disk capacity. The output contains `JUKEBOX.BIN` and `MUSIC.DAT`. Use the generated disk image directly. The player seeks into `MUSIC.DAT` by sector, so copying the two files onto another disk can change the layout it expects.

For a disk that starts with a specific GMC slot selected, build the player and call the Python packer directly:

```sh
make -f Makefile.coco3 pcjrjukebox
python3 tools/coco3/pcjrjukebox.py build/PCJR-JUKEBOX-GMC1.DSK \
    /path/to/maniac /path/to/zak /path/to/loom /path/to/indy3 \
    /path/to/monkey/DISK01.LEC --gmc-slot 1
```

### Run in MAME

This example uses MAME's 64 KB CoCo profile, a GMC in Multi-Pak slot 1, and a floppy controller in slot 4. Keep MAME at 100% speed when listening to live audio.

```sh
mame coco -ramsize 64k -ext multi \
    -ext:multi:slot1 gmc -ext:multi:slot4 fdc \
    -flop1 build/PCJR-JUKEBOX-GMC1.DSK -sound auto -throttle -speed 1.0
```

For an SSC or xSID test, use the standard jukebox disk and replace `gmc` with `ssc` or `xsid`. Supply the required ROM images through MAME's ROM path. In Disk BASIC, type `LOADM"JUKEBOX"`, wait for `OK`, then type `EXEC`. See the [jukebox controls](README.md#pcjr-jukebox-for-the-64-kb-coco-2) for album and track selection.
