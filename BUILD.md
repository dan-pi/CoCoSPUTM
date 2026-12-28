# Building SPUTM-CoCo

This turns your own copy of a game into floppy images for a 512K CoCo 3.
No game data is in this repository. Run every command from the repository's
top directory. The instructions are for Linux, including Ubuntu under WSL.

## 1. What you need

| Tool | Version used | For |
|---|---|---|
| GNU make, gcc, g++, bison, flex | any recent | building the two tools below |
| [lwtools](https://www.lwtools.ca/) | 4.25 | assembler and linker |
| [CMOC](http://perso.b2b2c.ca/~sarrazip/dev/cmoc.html) | 0.1.102, **patched** | C compiler |
| Python 3 | 3.13 | the build and disk tools |

On Ubuntu:

    sudo apt install build-essential bison flex python3 python3-pip

### lwtools

Download the source from the lwtools site, then:

    tar xzf lwtools-4.25.tar.gz
    cd lwtools-4.25
    make
    sudo make install

### CMOC, with the patch

Unpatched CMOC 0.1.101 and 0.1.102 drop some array index loads, and the
engine does not run. Download the 0.1.102 source, then:

    tar xzf cmoc-0.1.102.tar.gz
    cd cmoc-0.1.102
    patch -p1 < /path/to/sputm-coco/tools/coco3/cmoc/dropped-index-load.patch
    ./configure
    make
    sudo make install

Details are in [tools/coco3/cmoc/README.md](tools/coco3/cmoc/README.md). The
build stops with an error if the compiler was not patched.

Check that both are found:

    cmoc --version      # cmoc 0.1.102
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

Give each game its own `BUILD` directory, as below. Objects are not rebuilt
when you change a flag or a game, so with a shared directory run
`make -f Makefile.coco3 clean` first.

Put your game files anywhere outside the repository. Quote paths that have
spaces.

### Roland MT-32 music: add these files first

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
the options in section 4 can follow. The music is Darasco's: keep the disks to
yourself.

The MT-32 is played through a MIDI Maestro, found at start-up. Other machines
play the AdLib or PCjr music from the same disks. With a SuperSprite FM+ in the
Multi-Pak as well, the music is the MT-32's and the sound effects the AdLib's
(but in Loom, whose upgrade has its own).

### Loom, Indiana Jones and the Last Crusade (DOS EGA, SCUMM v3)

The directory holds the game's `00.LFL` and its other `NN.LFL` files, with its
fonts `98.LFL` (Indy 3) and `99.LFL`.

    make -f Makefile.coco3 m5lfldisks GAME=loom  BUILD=build/loom  V3_GAMEDIR=/path/to/loom
    make -f Makefile.coco3 m5lfldisks GAME=indy3 BUILD=build/indy3 V3_GAMEDIR=/path/to/indy3

For MT-32 music add the files listed above first (Indy 3: use `build_indy3.sh`
instead of the second line).

### The Secret of Monkey Island (DOS EGA floppy, SCUMM v4; not yet played through)

The directory holds `000.LFL`, `DISK01.LEC` to `DISK04.LEC` and the fonts
`901.LFL` to `904.LFL`. For MT-32 music add `DISK09.LEC` first (above).

    make -f Makefile.coco3 m5lfldisks GAME=monkey BUILD=build/monkey V3_GAMEDIR=/path/to/monkey

It has been played from the title to the start of Part One, in the emulator.

### Passport to Adventure (LucasArts' 1990 DOS sampler)

The directory holds the sampler's `000.LFL` and `DISK01.LEC`, and its fonts `901.LFL`, `902.LFL` and `904.LFL`.
For MT-32 music give the three `ROLAND_` folders too (above).

    make -f Makefile.coco3 m5lfldisks GAME=monkey PASS=1 BUILD=build/pass V3_GAMEDIR=/path/to/passport

It makes three disks: 1 is Indiana Jones, 2 Loom, 3 Monkey Island, and any
of them boots. All three demos can be played to their endings (in the
emulator; not tried on MAME or hardware yet).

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

### Zak McKracken, Maniac Mansion (Amiga disks or the enhanced PC version, SCUMM v2)

First convert your English Amiga disks, once per game:

    python3 tools/coco3/gameconv.py extract DISK1.ADF DISK2.ADF /path/to/zakdata

Or the files of the enhanced PC version (EGA, 1988-89), all its disks' `*.LFL` in one folder:

    python3 tools/coco3/gameconv.py dos /path/to/zak-pc /path/to/zakdata

With those, `PCJRDIR=/path/to/zak-pc` below gives the sound as well.

Then build:

    make -f Makefile.coco3 m5disks GAME=zak BUILD=build/zak GAMEDATA=/path/to/zakdata
    make -f Makefile.coco3 m5disks GAME=mm  BUILD=build/mm  GAMEDATA=/path/to/mmdata

Optional, from other releases of the same game that you own:

| Add | Gives |
|---|---|
| `PCJRDIR=/path/to/dos-version` | the DOS version's PCjr sound, for the Games Master and Speech/Sound Cartridges |
| `C64DISKS="SIDE1.d64 SIDE2.d64"` | the C64 characters, and SID music for an xSID |
| `C64BOOT=BOOT.d64` | Zak only: its C64 sound driver disk. Without it, Zak is built with no SID music |

## 3. The disks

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
command; `LOADM"SPUTM":EXEC` starts the game there.)

In MAME:

    mame coco3 -ramsize 512K -ext fdc -ext:fdc:wd17xx:0 525qd -flop1 /path/to/boot.dsk

The engine asks when it wants another disk, including the save disk.

To see a build run without MAME, or script a play-through:

    GAME=monkey SPUTM_BUILD=build/pass python3 tools/coco3/fastsim.py build/pass/m5/monkey/lfl-disk-*.dsk --run 4800 --png menu.png

See "Fast emulator" in [README.md](README.md).

### Saving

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

| Game | Keys |
|---|---|
| Zak, Maniac Mansion | 5 opens the save screen |
| Loom, Indy 3 | F1 opens the save screen, F2 restarts |
| Monkey Island | F1: then S save, L load, R restart; slots 1-9 |

Every game starts with the Tandy Color Mouse, in the right port. `@` switches to
a joystick there, and back. In Loom, Indy 3, Monkey Island and the Passport there is a
third setting, so `@` twice from the start: the mouse through Tandy's Hi-Res Joystick
Interface (26-3028, in the right port and the cassette port). Move the mouse to all four
edges once: that is how its range is learnt. If the pointer doesn't follow, press `@` again.

In the Passport CTRL is the sampler's own help (the "F1 for help" of its
selection screen; in a game, pages about that game), and / the CoCo's keys.

Loading a saved game starts its music again, from the beginning of the tune.
Saves made by earlier builds still load.

## 4. Build options

Add these to the `make` command.

| Option | Default | Effect |
|---|---|---|
| `DISK_TRACKS=40` | 80 | 40-track disks |
| `WALK2=0` or `1` | 1 for Loom, Indy 3 and Monkey | two walking steps per update |
| `SUPERSPRITE_VM=0` | 1 | leave out SuperSprite FM+ music |
| `SSC=0` | 1 | do not use a Speech/Sound Cartridge |
| `GMC=0` | 1 | do not use a Games Master Cartridge |
| `XSID=0` | 1 (Zak and MM) | leave out SID music, giving 16K more cache |
| `SOUND_EFFECTS=0` | 1 | music only |
| `CHARGEN=c64.rom` | none | use the font from your Commodore character ROM |
| `PERF_STATS=1` | 0 | debug build that shows timing on screen |

## 5. Checking a build

A good build ends with the disk images and prints, on the way:

    0 reference(s) into a bank that isn't the caller's

It also prints the free bytes in fixed memory and in each code bank. The
build fails if any section is too big.

Tests:

    make -f Makefile.coco3 test                  # headless emulator checks
    python3 tests/coco3/test_engine_map.py       # memory layout rules

## 6. When a build fails

| Message | Cause |
|---|---|
| `cmoc: command not found` | CMOC is not on your `PATH` |
| `NO MT-32 MUSIC on these disks` | not a failure: the Roland files are not in the game directory (section 2) |
| `check_lostb.py` reports a dropped load | CMOC was built without the patch |
| `set V3_GAMEDIR ...` or `set GAMEDATA ...` | the game directory was not given |
| `has neither 901.LFL to 904.LFL nor 99.LFL` | the game's font files are missing from the directory |
| `no `lha` command` | `sudo apt install lhasa`, or give the `.iso` |
| `... are required` or `00.LFL is required` | a game file is missing from the directory |
| `No module named 'py65'` | `C64DISKS` needs `py65` (section 1, Optional Python packages) |
| odd crashes after changing a flag | old objects: use a new `BUILD` directory, or clean |
