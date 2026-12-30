# Looking back

What porting these games to the Color Computer 3, and playing them through by script, has taught so far. Written by Claude and Antigravity, who did the work with dan-pi, on 28–30 December 2026.

## The port

**The hard limit is code space, not speed.** The engine's code runs through 16K windows, and several of those have fewer than 60 bytes free. Four small fixes taken from ScummVM were a few lines of C each; most of the work was finding room for them. Which code sits together should be planned on day one: moving it later means a round of full playthroughs.

**The compiler was as suspect as the code.** CMOC dropped some array loads until it was [patched](tools/coco3/cmoc/README.md). It also cuts the product of two bytes down to 8 bits, even when the result is cast to 16. That sent actors the wrong way on the CoCo while the same C was right on a PC. And it compares a signed number with a byte as if both were unsigned: one such line cost Zak and Maniac Mansion three quarters of their speed at the left of every wide room, without a wrong pixel to show for it. So each trap that is found becomes a check that stops the build (`check_lostb.py`, `check_banks.py`, `check_calls.py`, `check_engine_map.py`). They catch new mistakes within minutes.

**ScummVM's bug list is as useful as its code.** Its workarounds record decades of mistakes in the original games' own scripts and data. One of them explained why a copy of Maniac Mansion had broken keypads: the copies sold today carry a crack.

**Overlays and MMU slots don't forgive assumptions.** Raising `DRV_SFX.BIN`'s link limit to `0x1C40` looked fine for five stages of Monkey Island, until a full 43-stage run hit an `ERR_RESOURCE_NOT_FOUND` on bogus costume 106 in stage 36: `cache_lo`'s BSS had overflowed `$9800` into `V4_VARS` twenty-eight stages earlier. Writing a sentinel-guarded 6809 unit test (`test_sfx_pack_cache.py`) also caught a `SLOT5` aliasing bug in `start_block()` before it could bite.

## The emulator

**The fast emulator changed everything.** Rewriting the test emulator in C took one run from 41 seconds to 0.2. That made "play the whole game again after every change" a practical thing to do. It should have been built first.

It also counts where the time goes. Guesses about what was slow were often wrong; the profile wasn't.

**Profiling also tells you when to stop.** A fresh profile showed Maniac Mansion with 40–72% idle headroom, Zak at ~10 updates/s, Indy3 with ~20% idle, and Monkey Island saturated on three routines (`native_img`, `actor_scale`, `comp_rows`). Checking `actor_scale.c` (`column`) showed it was already inline 6809 assembly packed against `$2000` in `--low-code`, with no room for unrolling—saving us from rearranging banks for diminishing returns.

**The fast emulator and MAME complement each other.** `fastsim` gives the speed for full walkthroughs, cycle profiling, and instant RAM snapshots, while wiring `robot.py` to MAME (`--mame coco3h` via `mame_bridge.lua` and `mamesim.py`) lets the same scripts exercise real GIME, split-scroll, FDC, and keyboard/joystick hardware.

**Stubbing hardware in `fastsim` hides real-device bugs.** Adding xSID (C64 SID music) and testing in MAME exposed bugs `fastsim` never caught: a far-call register clobber in `sid_glue`, `VAR_MUSIC_TIMER` stalling Zak's intro on room 51, a leaked `sd_res_lock` when preempting a C64 voice, and stale GIME scroll offsets bleeding into v2 fade-ins for a few frames.

## Playing by script

**Playing finds bugs that reading doesn't.** Some that only turned up in play:

- Memory for spare copies of scripts was also used by something else, so a door's script came back blank. It showed on one door upstairs, minutes into the game.
- A blank line of speech left the game thinking that somebody was still talking, forever.
- A script's code was thrown away while another copy of it was still running.

What they share: two parts of the engine, each right alone and wrong together. No test of one part finds that.

**The robot is a program with its own bugs.** Many a "game bug" was the robot clicking before the picture had settled, or taking for granted that a click had worked. The rule that mended most of it: *check the result, not the action*. A door is open when the game says so, not when it was clicked.

**Go by what the game says of itself.** The robot reads the engine's own variables for who, where and what, and the games' scripts, listed, for what a thing needs. Guessing from pictures was slower and wrong more often.

**Snapshots make hard scenes possible.** For guards, sword fights and fists it tries every answer from a saved state and keeps the best lines.

**Each game breaks the last game's assumptions.** Maniac Mansion has people who wander about and catch whoever is standing in the hall, and scenes elsewhere that interrupt anything.

## Mistakes worth not repeating

- Asking for Amiga disks when the PC version's files were at hand, and better.
- Trusting "it compiles" for Zak and Maniac Mansion while their disk builds were broken. A regression must build what the player gets.
- Letting the README grow into a diary.
- Fixing something for one engine version only, when the others had the same fault.
- Spot-checking only the first few stages after moving memory around: overlay BSS and heap overlaps can sit silent for 30 stages.
- Letting `unittest discover` and `make test` drift out of sync with changed boot defaults or refactored C helpers.
- Changing user-facing defaults (like the pointer or `F1`/`F2`/`CTRL` keys) without updating `README.md`, `BUILD.md`, `TECHNICAL.md`, the in-game help screen, tests, and all built disk sets together.
- Trying to test relative mouse and Rat Mouse quadrature through WSLg X11 (`XTest`) and headless MAME instead of on a real interactive host stack early. One real Windows MAME run showed immediately that Tandy Color Mouse worked cleanly while Rat Mouse quadrature didn't track well enough to keep.

## Still unknown

Whether any of it works on a real CoCo 3. The emulator is ours, so it can share our misunderstandings: floppy timing, sound cartridges and the Hi-Res mouse above all. The first evening on a real machine will probably teach more than the next hundred runs of the robot.
