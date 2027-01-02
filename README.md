# CoCoSPUTM

Plays LucasArts' classic SCUMM adventures on a Tandy Color Computer 3 with 512K, from floppy disks made out of **your own copy** of the game. No game data is included.

| Game | Version to use | Played through* |
|---|---|---|
| Maniac Mansion | enhanced PC (EGA, 1988) | yes (Dave, Bernard and Razor) |
| Zak McKracken and the Alien Mindbenders | enhanced PC (EGA, 1988) | yes |
| Loom | PC EGA floppy | yes |
| Indiana Jones and the Last Crusade | PC EGA floppy | yes |
| The Secret of Monkey Island | PC EGA floppy | yes |
| Passport to Adventure (1990 sampler) | PC | yes, its three demos |

\* From start to end by a script, in the project's own CoCo 3 emulator and by one route: see [PLAYTESTING.md](PLAYTESTING.md). **None of this has been tried on a real CoCo 3 yet.** Reports are welcome.

## What you need

- A Color Computer 3 with 512K. A Hitachi 6309 is found and used, and so is memory past 512K.
- A floppy controller and 80-track double-sided drives, or something that acts as them. 40-track disks can be made too.
- A mouse or a joystick in the right port. The keyboard's arrow keys work as well.
- A sound cartridge if you want sound: there is none without one.

| Sound hardware | What it plays |
|---|---|
| Roland MT-32 on a MIDI Maestro | Loom, Indy 3, Monkey Island, Passport (with extra files: see BUILD.md) |
| SuperSprite FM+ or an OPL card | the AdLib music and effects of the same four |
| Games Master Cartridge, Speech/Sound Cartridge | every game's PCjr/Tandy sound |
| xSID | used for all games if fitted: Zak's and Maniac Mansion's C64 music, or PCjr sound on the other games |

> **MT-32 owners:** the Roland music is in separate files that you add *before* building: Loom's `82.LFL` to `85.LFL`, Monkey Island's `DISK09.LEC`, and Darasco's CD32 port for Indy 3. Passport takes its music from all three. Without them the disks have no MT-32 music.

## Making the disks

[BUILD.md](BUILD.md) has the steps for every game: installing the tools, building, and which disk is which. With the tools in place, one game is one command:

    make -f Makefile.coco3 m5lfldisks GAME=loom BUILD=build/loom V3_GAMEDIR=/path/to/loom

## Playing

Put the boot disk in drive 0 and type `DOS`. Point and click as on a PC; the game asks when it wants another disk (or build with `SD=1` to pack the entire game into a single CoCoSDC LBA `.DSK` image with zero swaps). (For MAME command-line options — 6309 `coco3h`, Multi-Pak sound/MIDI cartridges, and mouse/Hi-Res — see [BUILD.md](BUILD.md#3-running-the-disks).)

Example MAME command with Multi-Pak (SuperSprite FM+, Speech/Sound Cartridge, Roland MT-32 / Munt, and two 80-track drives):

    mame coco3h -ramsize 512K -ext multi \
        -ext:multi:slot1 ssfm \
        -ext:multi:slot2 ssc \
        -ext:multi:slot3 midi -midiout2 "MT-32 Synth Emulator" \
        -ext:multi:slot4 fdc \
        -ext:multi:slot4:fdc:wd17xx:0 525qd -flop1 /path/to/lfl-boot.dsk \
        -ext:multi:slot4:fdc:wd17xx:1 525qd -flop2 /path/to/lfl-data-02.dsk -mouse -ui_active

With Roland MT-32, using two drives and keeping Disk 1 (`lfl-boot.dsk`) in drive 0 (`-flop1`) is preferable: all Roland tunes live on Disk 1, so only data disks need to be swapped in drive 1 (`-flop2`).

Example MAME command with xSID (CoCo X-SID in slot 1, and two 80-track drives):

    mame coco3h -ramsize 512K -ext multi \
        -ext:multi:slot1 xsid \
        -ext:multi:slot4 fdc \
        -ext:multi:slot4:fdc:wd17xx:0 525qd -flop1 /path/to/ZAK1.DSK \
        -ext:multi:slot4:fdc:wd17xx:1 525qd -flop2 /path/to/ZAK2.DSK -mouse -ui_active

| Key | Does |
|---|---|
| `@` | cycles from joystick to Color Mouse, Hi-Res interface, and back |
| Arrow keys | move the pointer |
| BREAK, or the second button | skips a scene (in Loom the second button clicks) |
| `.` | skips a line of speech |
| `,` and `;` | slower and faster text |
| F1 (or 0 in Zak and Maniac Mansion) | help |
| F2 (or 5 in Zak and Maniac Mansion) | save and load |
| CTRL (or 8 in Zak and Maniac Mansion; CLEAR/Home in MM/Zak) | start again (Monkey Island: F2, then R) |
| 1, 2, 3 | Zak and Maniac Mansion: play that person (1-4 in Zak) |
| `i` | Indy 3: your IQ points |

The games start with a joystick in the right port (leave the stick at rest on startup so its centre is learnt). Press `@` (`[` in MAME's emulated keyboard) once for the Tandy Color Mouse (in MAME, pass `-mouse -adstick_device mouse`), or twice for the Hi-Res interface (only tried in the emulator).

Saved games are ordinary files on any `DSKINI`-formatted disk, in drive 0 or 1.

**How fast is it?** The games ask for 10 updates a second. In the emulator Zak makes 6 to 10, Loom 5 to 8, Monkey Island and Indy 3 roughly 2 to 5. Changing rooms takes about 3 to 16 seconds.

## PCjr Jukebox for the 64 KB CoCo 2

The standalone jukebox plays PCjr/Tandy music on a **64 KB Color Computer 2** at normal CPU speed. It uses one 40-track, single-sided Disk BASIC disk and a GMC, xSID, or Speech/Sound Cartridge (SSC). The five albums are Maniac Mansion, Zak McKracken, Loom, Indiana Jones and the Last Crusade, and The Secret of Monkey Island.

Insert the jukebox disk in drive 0. At the Disk BASIC prompt, enter these commands separately:

```basic
LOADM"JUKEBOX"
EXEC
```

Use **Up/Down** and **Enter** to select an album, or press **1–5**. The menu highlights the selected album in reverse video. During playback, **Up/Down** starts the previous or next album, **Left/Right** changes tracks, **P** pauses or resumes, **S** toggles shuffle, and **R** toggles track repeat. The player advances through the album on its own and returns to the menu at the end when shuffle and repeat are off. The playback screen shows the track number, credits, loading dots, and four channel meters.

If the GMC probe misses the cartridge, press **G** on the album menu to cycle through Multi-Pak slots **1–3**. **0** uses automatic detection. See [Building and running the PCjr Jukebox](BUILD.md#9-pcjr-jukebox-for-the-coco-2) for the disk builder and a MAME setup with audio enabled.

## More to read

| | |
|---|---|
| [BUILD.md](BUILD.md) | building the disks, saving, build options, what to do when a build fails |
| [PLAYTESTING.md](PLAYTESTING.md) | the robot that plays the games through, and what it has found |
| [TECHNICAL.md](TECHNICAL.md) | how the engine works: memory, code banks, drawing, disks, sound, the fast emulator |
| [BUILD_PLAN.md](BUILD_PLAN.md) | what is done, what is left, and how it compares with ScummVM |
| [RETROSPECTIVE.md](RETROSPECTIVE.md) | what this work has taught, and what is still unknown |

The source is in `src/`, with the CoCo 3's own part in `src/platform/coco3/`; the build tools and emulators are in `tools/coco3/`, the tests in `tests/coco3/`.

## Credits and licence

CoCoSPUTM began as a port of [MEGASPUTM](https://codeberg.org/kibo/megasputm), kibo's SCUMM v2 interpreter for the MEGA65, and still shares its core (`SPUTM` being Lucasfilm's original name for the runtime, "Scumm Presentation Utility (tm)").

Special thanks to the ScummVM Team, whose code and wiki made both possible.

Indy 3's MT-32 music is by Darasco, from the [2026 CD32 port](https://eab.abime.net/showthread.php?t=124090) of the game. It isn't in this repository; the build takes it out of the port's own file.

GPL-3.0-only: see [COPYING](COPYING), [COPYRIGHT](COPYRIGHT) and [COPYRIGHT.SCUMMVM](COPYRIGHT.SCUMMVM). The games belong to their owners.
