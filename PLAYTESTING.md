# Playing the games through, by script

An adventure game has hours of rooms, and a fault can sit in any of them. Playing
them all by hand after every change isn't possible, so a script does it: a robot
plays the built game in an emulator, as a player would, and stops where something
is wrong. This page says how it works, how to run it and how to add to it.

    python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey
    FASTSIM_6309=1 python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey
    python3 tools/coco3/playtest/monkey.py /path/to/monkey build/monkey --mame coco3h

plays *The Secret of Monkey Island* from switching on, as far as the walkthrough
goes. The four hours or so to the end of the trials take a little over a minute.
Set `FASTSIM_6309=1` (or pass `--6309` to `tools/coco3/fastsim.py`) to test the
Hitachi 6309 native-mode paths.

## The parts

| | |
|---|---|
| `tools/coco3/fastsim.py`, `fastsim.c` | the CoCo 3: its 6809, GIME and interrupts in C. It runs the real build, the same bytes that go on the disks |
| `tools/coco3/mamesim.py`, `mame_bridge.lua` | live MAME backend (`--mame coco3` or `--mame coco3h`, default `coco3h`) over named FIFOs |
| `tools/coco3/playtest/robot.py` | the player: it looks, points and clicks |
| `tools/coco3/playtest/monkey.py` | the walkthrough: what to do, in words |

### The robot sees

It reads the engine's memory, where a player would look at the screen: the room,
where Guybrush stands, the verbs, the answers on offer (their words), what is
carried and by whom. The names and places of things come from the game's own
files. `engine.map`, made by the build, says where each variable is, so nothing
has to be changed when the engine is.

### It plays with the pointer only

It never sets a variable to get past a puzzle. To pick something up it clicks on
the verb, moves the pointer over the thing, *waits until the game names it* and
clicks. So the pointer, the verbs, walking, the scripts, drawing and disk reads
are all tried along the way, as in real play.

### A walkthrough reads like one

```python
def leaders(r):
    """the pirate leaders, who set the three trials"""
    r.go(437, 28, opened=True)              # the bar's door; room 28
    r.do("talk", 332, wait=False)
    r.talk("I want to be a pirate", "about mastering the sword", "thievery",
           "treasure hunting", "running along")
```

| Order | |
|---|---|
| `r.go(thing, room, opened=True)` | through a door or along a path; it must end in that room |
| `r.do("pick", thing, expect=...)`, `r.do("use", thing, other)` | a verb with one thing or two; it scrolls the room or the inventory to them, and `expect` checks the top-row dialog (`r.dialog()`) |
| `r.talk("words", ...)` | answers until the talk is over: the first of these that is on offer |
| `r.settle()`, `r.until(test, frames)` | waiting |
| `r.keep("note")` | a picture for the sheet |

The numbers are the game's own; 1 to 12 are people. `python3 tools/coco3/v4data.py` reads its files;
`robot.objects` has every object's name, room and place.

## What it leaves

In `build/playtest`, for each stage:

- `stage-N.png`, a sheet of pictures, each with its frame and room;
- `stage-N.sav`, the whole machine as it was at the end. `--from N+1` goes on from
  there in an instant. It holds the engine too, so after a new build start from
  stage 0 (it says so).

A stage fails if the engine stops with an error, if the game doesn't settle, or if
it isn't where the walkthrough says. `--midi` and `--fm 1` play with a sound card.

## When it stops

First, whose fault is it? Look at the sheet. The robot is wrong as often as the
game: it clicked before the game had seen the pointer, or took the pause before a
talk for its end. If a patient player would have the same trouble, it is the game.

Then, with `robot.make(build, game_dir)` from Python:

1. **Go back** to the stage before (`restore`), so that each try takes a second.
2. **Ask who**: `r.hook("_function", f, bank)` calls `f` when the engine gets to a
   function; `r.argument(n)` is what it was called with.
3. **Ask what**: `r.scripts()` says which of the game's scripts are running and
   where each of them is.
4. **Compare with ScummVM**: what does it do at that instruction?

### What it has found so far (28 December 2026)

Monkey Island from switching on to its credits, in 43 stages. None of these
had shown in months of building, as nobody had got that far.

**A crash.** The first thing the game wants is that you talk to the pirate leaders.
*Engine error 7*, out of memory, as Guybrush got to their table. Hooking the
function that finds room for the characters' artwork showed three of 9.7K asked for
at once, with room for two. The inventory's memory was twice what all the objects
of the game need; half of it went to the characters.

**A hang.** Then he stood at the table for ever. `scripts()` had the talk's script
at the same byte every time: *wait for the camera*. The camera was where it should
be, but another script asked for that place again on every turn, and the engine took
that for a camera on its way. ScummVM compares the places; now so does this.

**Another crash**, at the circus: *engine error 14*. The store for the verbs' and
the answers' texts was too small for a talkative game. Some code moved out of the
low memory, and the store grew by half.

**The compiler.** The brothers wanted a helmet, but the pot couldn't be given to
them: the game saw nobody under the pointer. The function that looks was right in C
and wrong in the listing: the optimiser had dropped the load of an array's index. It
did the same where Guybrush turns to what he has walked to, and in Zak's and Maniac
Mansion's redrawing. The compiler has a patch for it, and the build looks for what
it leaves (`tools/coco3/cmoc`, `check_lostb.py`).

**Half an answer.** *Of course I have a helmet. What sort of idiot do* and there it
ended: the original breaks its long answers into two lines, and the engine drew one,
of 60 letters. Both lines are there now, and both can be clicked.

**Off the top of the world.** Leaving the circus, Guybrush walked up out of the
picture and on, without end. The clearing's script slows him down where the path
narrows; if that came while he was turning, his step stayed as long as before, and
stepped over the point where he should have turned off.

**No forest.** *Engine error 5* on its edge. The forest is twenty rooms with one
picture; the table that says so was left out of the build for these games, by an
`#ifndef` meant for Maniac Mansion.

**Room, but not in one piece.** The tour (below) stopped in two places on Monkey
Island: Guybrush's artwork was in the middle of the characters' memory, and Herman
Toothrot's didn't fit on either side. Guybrush has the far end now.

**One of its own making.** The two-line answers used letter 1 for a new line, and
letter 1 is half of the inventory's arrow. The robot didn't mind; the pictures of its
stages showed it. They are there to be looked at.

**The wrong colours.** The Governor's hall was yellow. In EGA a room can swap colours
for its own mood; the original takes that back on leaving, and here it stayed for all the
rooms after it (another `#ifndef`). It had looked right for months, as a tester starts
in a different place than a player comes from. The verbs are green now, and the
inventory magenta, as in the EGA game.

**A cake out of reach.** *I can't reach it,* said Guybrush of the cake in his pocket.
Something carried is where its owner is, but in the room it came from the engine
measured the way to where it had been.

**One verb too many.** *Engine error 17*, in the fight for the idol: the game makes a
verb for the occasion, its 50th, and there was room for 49. It only happened if there had been
enough talking before, so two runs had gone through.

**Arrows under the words.** With more than six insults to choose from there are arrows to
scroll them. They were in the middle of the screen, under the text, so the best answers
couldn't be reached. The game's own arrows are three rows high, and are drawn so now.

**Too much Stan.** *Engine error 7* on the way to his office: Stan, whose jacket alone
takes most of 16K, Guybrush, the ship yard and a script as long as Stan's patter don't
fit together. The characters have a fourth block now, lent by the music.

**Ten lines of a recipe.** The page that tells how to cook oneself to Monkey Island has
18 lines, put up one by one, and the engine remembered ten. Then the page couldn't be
put away: it is a room, and leaving a room stops the scripts of the things in it.
Those of things Guybrush carries, such as this paper, have to go on.

**Half a pirate.** In front of the captain's bench Guybrush had no head. What hides a
character is a second picture of the room, black and white, and where he stands says
whether it counts. Six of Monkey Island's rooms have *two* of those, for near and far,
and the engine read one. The other is kept in the rows below the picture, which are
in memory anyway. No run would have stopped for this one either.

**Hell with holes in it.** The catacombs under the monkey head had flat red where there
should be walls. A room and all the pictures of its things are loaded in one piece, and
past 44K the rest of the pictures were left out, without a word. Six rooms are larger.
So nobody had seen the monkey's mouth open, the mugs in the SCUMM Bar, or some of the
forest's stumps. The caves have 17 pictures twice; now they are loaded once, the limit is
higher, and the characters are packed closer to make up for it. Only the bar still
goes without: some of its regulars and two of its five mugs don't fit.

**Smaller things.** Guybrush at a far door in the size he had close by; a column
of dots left of a long sentence.

**A slow room.** Not a fault, but a number: while the bar scrolls it is drawn less
than once a second, where Loom manages about five.

The robot had as many faults of its own.

**Pockets too small.** On the ghost ship, a crate's contents were one thing too many: *engine
error 14*. By then Guybrush carries 6.6K of things and their scripts, and had 6K for them. He
has the whole 8K now.

**No room to say goodbye.** The cannibals' farewell stopped with *engine error 7*, no memory: there
was enough, but in pieces. The largest rooms now go to one end of the memory, so what is free stays
in one piece.

**The last scene of the game** crashed too (*error 17*): it makes nine answers to choose from while
all the usual commands are put away, and the table of commands was full. Ones that are off and
not coming back make way.

**Credits nobody could see.** They are written on nothing: no room, only black. The engine drew
nothing where there was no room, so "Days pass..." and the credits never showed. When they did,
each page lay on top of the last, because the black box that wipes the screen left the text alone.
The robot now counts the pages.

**Caught in the catacombs.** A click at the wrong moment, while the view was moving over, sent
Guybrush on when the game's script had told him to stop, and from then on he couldn't leave.
ScummVM's code reads the same; "stop where you are" now stops him.

**Scrolling.** Tracing that showed the catacombs' view taking more than three seconds for each
8 pixels. The engine prepared the whole picture again at every step. It now keeps what it has
and prepares the strips that come into view: four times as fast there. (The other games in
this engine, Loom, Indy 3 and the Passport, have it too.) To check it, the view was
scrolled and then redrawn whole: the depth masks came out the same to the byte, and the pictures
the same but for the pointer and whoever was moving.

**Double clicks that weren't.** Loom's double click is two clicks less than 40 ticks apart, by the
time the game sees them. By the waterspout, where an update takes a third of a second and more, one
double click in three came too late, and the wind's tune couldn't be learnt. Two clicks seen in
updates one after the other are a double click now: 12 of 12.

**Indy 3 stopped in its first room.** "Wait until he has walked there" is a command that is done
again each turn. In Indy 3 it went back one byte too few when the actor was a variable (two
bytes, where Zak and Maniac Mansion have one), so the script went on in the middle of a command.
The gym's opening never ended. It does now, and Indy can be moved.

**Indy 3's pockets.** What he carried could be seen and not used: the engine drew the list itself, as
for Zak and Maniac Mansion, and never ran the game's own script for it, which is what a click
asks. It runs now, as in Monkey Island.

**A walk without end.** In the Venice tunnels Indy, sent to a place no way leads to, walked off
and never stopped: the engine had stopped him, and in the same turn made one more step of the
walk before. That step took him off his place, so he was walking again. (All four games.)

**One script over another.** The big guard in Castle Brunwald drank his ale and then stood there
for good. Each guard on a floor has a copy of the same script, with the code in memory once. When
the first copy ended, the engine took the code to be free, and the next script loaded was put
over the one still running. Code stays now while any copy runs. (Every game.)

**The Grail temple didn't load.** A room of 30K with five people in it, whose costumes are 32K:
the engine stopped with "out of resource memory" at the temple's door. Loom and Monkey Island had
memory set aside for costumes; Indy 3 has it now too (16K, from the sounds).

**Every switch read off the disk.** Indy 3 gave each sound all the memory for sounds, so any two
pushed each other out, and the biplane's switches took four seconds a click. All its sounds fit in
one block each, and the click takes under one second now.

**The wrong stones.** In the second trial one steps on the letters of a name. The board is eight
strings; the engine keeps 14, and the original program's own messages, which are never shown, had
taken six. The last three rows were lost, so every stone there was deadly, the right ones too.

**Credits on top of credits.** Setting an object's state draws its columns again from top to
bottom in the original, and what was printed there is gone. The credits turn their pages that way.

**One sentence over another.** Clearing the inventory's lines made the engine forget the sentence
above them, too, and the next one was written over it: "Walk to upckage".

**Maniac Mansion** (`maniac.py`, 19 stages, 80 minutes of the game's time):

- An upstairs door opened and stayed shut. Its script came back from the resource cache
  as zeros: in builds with C64 sound (`XSID=1`, the default for Zak and Maniac Mansion) the
  list of the cache's blocks and the list of where each is free had come apart by one
  entry, so resources were kept in the view mask, which is redrawn all the time. The two
  are one list now, so they can't.
- After Nurse Edna had thrown Razor into the dungeon, the game thought for good that
  somebody was still talking. A blank line shuts everybody up; Loom and Indy 3 had this
  mended before, Zak and Maniac Mansion not.
- The copy sold today has cracked keypads: `gameconv.py` mends the script.

**Zak McKracken** (`zak.py`, 38 stages, about three hours of the game's time) stopped nowhere for the engine's sake.
It did run out of time: a bird that Zak sends for a scroll in Peru was caught by the aliens every
time, a few seconds short. The profiler said why. The game made 2.3 updates a second there, drawing
the whole picture afresh for a waterfall nobody could see:

    int16_t w = left - 12;                        /* below 0 at a room's left end */
    if (w > room_strip_count - 64) w = ...        /* a byte: CMOC compares unsigned, so -12 is large */

So the drawing window lay in the wrong place, and every change was a new picture, at the left end of
every wide room of Zak and Maniac Mansion. With the two lines the other way round it makes the full
10 updates. In C the comparison is signed, and in the compiler we use it isn't: `lint16.py` now
looks for it, and at once found two more, for things partly off the left edge.

## What is found is checked from then on

A fault that a tool can see should not need a playthrough to be found again:

| Check, in every build | From | What it looks for |
|---|---|---|
| `check_limits.py` | the cut answer, the short recipe, half a pirate, the holes in Hell, errors 14 and 17 | reads all of Monkey Island's or the sampler's scripts and compares the longest texts, the names, the verbs, the lines that stay on a page, the depth planes, the pictures and the answers on show together with the sizes in the engine's source |
| `check_lostb.py` | the pot that couldn't be given | the compiler's output, for an array read or compared without its index |

And by hand, on a build's log: `lint16.py`, which has clang read the source as 16-bit code and takes
a byte for unsigned as CMOC does. It finds a number below zero compared with a byte (the bird that was too slow).

The first found, in a second, eleven more answers that would have been cut, in
rooms the robot has yet to see, and three in the sampler. They can't see what
depends on the moment: which characters are in a room together (error 7), or a script
that waits for ever. Those need playing.

## Insult sword fighting

The third trial can't be played from a list of clicks: the pirates come when they
come, and say what they like. The robot waits on the road between the fork and the
lookout, and fights whoever passes. The game numbers its insults, and the comebacks have
the same numbers; the robot reads the number of what was said, and looks for the comeback
among the choices on the screen. It is only offered what Guybrush has heard, so it
has to lose first. After about 20 fights, an hour and a half of play, it had 14 of the
16 comebacks, and that was enough for the Sword Master.

## Where the time goes

`profile.py` runs a saved stage in the C emulator and counts the 6809's cycles by function, alone
and with everything it calls, and how often a second the picture is updated:

    tools/coco3/playtest/profile.py GAME-FILES build/monkey build/playtest/stage-37.sav

The ghost ship's deck spent 35% of its time on one question scripts ask at every turn, how far
Guybrush is from a thing: each answer measured the way to every walkable area of the deck, in 32
bits. Now areas that can't be nearer are skipped, the last four answers are kept, and 16 bits do.
It went from 1.5 updates a second to 2.1. The new code was compared with the old on 3 million
random cases on a PC, and still sent Guybrush the wrong way on the CoCo: CMOC keeps 8 bits of a
byte times a byte. `check_lostb.py` stops the build at such a product now.

Later 6809 `profile.py` measurements on Monkey Island (after `actor_scale.c` unclipped `@pixl`,
2x-unrolled `mask_zero.asm`, and `inv_get_position_by_id` early exit):

| Stage | Room | Before | After | Key hotspot change |
|---|---|---|---|---|
| `stage-0.sav` | 33 (lookout / dock) | 2.7 updates/s | 2.8 updates/s | `_irq_wait_for_jiffy_timer` 5.0% -> 5.5% |
| `stage-1.sav` | 28 (SCUMM Bar) | 2.8 updates/s | 2.7 updates/s | `_mask_clear` 14.3% -> 10.5% cumulative (12.5% -> 7.6% self); `_v3_actor_mask_far` 18.1% -> 15.0% |
| `stage-2.sav` | 41 (kitchen) | 6.0 updates/s | 6.2 updates/s | `_mask_clear` 4.9% cumulative |
| `stage-15.sav` | 61 (Sword Master) | 10.0 updates/s | — | 62.9% idle in `_irq_wait_for_jiffy_timer` (at 10 Hz cap) |
| `stage-37.sav` | 77 (ghost ship) | 2.5 updates/s (up from 1.5 -> 2.1 earlier) | 2.5 updates/s | `_inv_get_position_by_id` 3.3% -> 1.9% self |

## Guards, and fists

Indy 3's guards let a man pass who says the right things, in the right clothes, to the right
guard. The robot has no list of answers. At each choice it keeps a snapshot of the whole machine,
tries every answer from it, and stays with the first that gets him past. Most take 5 to 20
answers, about a second. If nothing works, he waits a little and crosses when the guard is
elsewhere; and if that doesn't help either, there is a fight.

Fights need planning. Trying each blow and keeping the best one beat the drunken guard and lost to
a sober one, because the good moves look bad at first: waiting while the strength of a punch
comes back, or taking one to land a better one. So the robot keeps the twelve best positions at
once, each a snapshot. From each it tries every blow, block and step, and waiting, for 24 frames,
and keeps the best twelve of all that comes of it. What counts most is health, then stamina, then
the strength of the next punch. Three things had to be learnt: without stamina a blow costs
health, and a man is out only when both are gone; a blow on its way is not the same position as
standing still, though no number has changed; and a third of the places must go to lines that are
hitting, or he waits for ever. A fight takes 50 to 230 such turns, 10 to 60 seconds here.

## The tour

    python3 tools/coco3/playtest/rooms.py /path/to/monkey build/monkey --out tour.png

reads from the scripts every place Guybrush can be sent to, 94 of them, sends him to
each from the dock, stays for half a minute and notes the engine's errors. It takes
about a minute, and makes one picture of the whole game. It doesn't show that the
game can be played through, but it finds in that minute what a playthrough would come to
hours later.

## What it doesn't show

- **Disks take no time** in this emulator, so waits are longer on a CoCo.
- It has a 6809 and 512K. The 6309 paths and real drives, monitors and sound
  cartridges need the real thing.
- It checks that the game goes on, not that it looks right. Look at the sheets.
- One route through the game: what the walkthrough doesn't try, nobody has tried.

## People who don't wait

Maniac Mansion is played with three kids at once, in a house whose people wander about.
`scumm2.py` has what is common to it and Zak: the older engine's screen, verbs, pockets and
people, plus `r.dialog()` / `r.do(..., expect=...)` to verify top-row text responses from `_text_chr` before `settle()` clears them (`maniac.py` checks the door mat and locked front door; `zak.py` checks the phone bill and wallpaper). What `maniac.py` had to learn:

- Whoever stands in a hall is caught sooner or later, so each kid is left in a room where
  nobody comes.
- Scenes elsewhere come between at any time and undo what was clicked. Every step is
  checked by its result, and done again if a scene came.
- Being caught is of use: two kids are thrown into the dungeon on purpose, one with the
  card key and one with the glowing key, because that is where the lab's door is.
- The loose brick opens the dungeon for three seconds. That is long enough to change to the
  other kid and send him through, but only just.
- It takes the codes from the game's variables, where a player has the manual, the poster
  and Dr. Fred's score. They are there only once the game has made them up: the lab's not
  before the wires are mended and Dr. Fred has played.

## Around the world, and to Mars

Zak McKracken is four people, nine airports, two planets and a bird. What `zak.py` had to learn:

- Money is real. Every flight costs, so the way round the world is planned: he ends with $548.
- So is air. The girls on Mars use up their oxygen while Zak is flying about on Earth, so before
  the long part they go back to the van and fill their tanks. Zak puts his oxygen on before the
  fish bowl: the other way round is short, and the last thing he does.
- Things that must be quick are not looked at first. The robot otherwise asks "What is" before
  each click. Not with a policeman coming (the flagpole, then the yak), a stewardess who mops for
  half a minute (an egg in the microwave), a tram that leaves in twenty seconds with three
  people to put on it, or the aliens, who come about 75 seconds after the blue crystal is used.
- Who stands where is half of the puzzle. Up in the pyramid on Mars nobody gets past the open
  stairs, so Leslie, who holds them open from below, has to let go once the others are up.
- A maze is a list of doors read from the rooms' own scripts, and the jungle is "any way but
  back", five times.
- It takes some things from the game's variables that a player sees: the shaman's dance, the
  wall drawings, and what the hieroglyphs say. Each has its place in the story, and the robot goes by
  most of them, but in Mexico and on the Sphinx it draws what it would see on Mars only later, or not at all.

## How far each game has been played

`BUILD_PLAN.md`, "Where it stands", has the table. Loom and the Passport's demos
were played through with earlier scripts, which are not in the repository; the
robot knows Monkey Island. `maniac.py` plays Maniac Mansion to its end, and `zak.py` Zak McKracken to his. `indy3.py` plays Indy 3
from the gym to THE END, by the biplane, the three trials and the Grail, in 33 stages (pass `codes.txt` as the third argument to test with the manual's translation table, or omit it to read the expected signs from `var[99..102]`). Another game needs its own numbers at the top of
`robot.py`: the verbs, and the script variables that say what is under the pointer
and what is carried.

## The scroll split, and trusting the emulator

The Maniac Mansion opening once showed the title screen in its bottom left: on a quiet machine the
timer is at 0, and enabling the timer's interrupt then fires it at once, so the picture's sideways
offset went on at the top of the frame and off halfway down. MAME does this; the fast emulator didn't,
and every replay looked right. It now follows MAME here (and only the write of `$FF94` starts the
count), has a PAL machine, and `tests/coco3/test_split_scroll.py` checks the lines at which the offset
goes on and off on both:

    python3 tests/coco3/test_split_scroll.py /path/to/maniac build/mm

Rules for the engine, learnt there and in MAME:

- Load the timer first, acknowledge, then enable its interrupt.
- The split counts from the vsync's own FIRQ, locked to the end of a line (HBORD): a sound tick can
  hold the FIRQ up for most of a line, and the IRQ's work for several. The GIME takes an offset at a
  line's start, so a switch must fall inside the line before.
- While the disk is read the split goes on (`fdc_asm.asm`, `xfer_split`): else the text or the picture
  jumped sideways at every read in a scrolled room.

## Sound cards, and an MT-32

The fast emulator has a Speech/Sound Cartridge, or `sid=True` an xSID, `fm=1` an FM+, `fm=2` an OPL,
`midi=True` a MIDI Maestro, and `--wav out.wav` on `tools/coco3/fastsim.py` (via `tools/coco3/audiowav.py`)
records GMC/SSC audio. `tests/coco3/test_v2_sound.py` checks that Zak and Maniac Mansion have
their sounds on the disks and that the chip gets them. `tools/coco3/mt32.py` is an MT-32 that listens:
it checks the SysEx checksums and the messages, and saves what was played as a MIDI file, for an MT-32
or for Munt (which needs Roland's ROMs):

    python3 tests/coco3/test_mt32_sim.py /path/to/monkey build/monkey monkey.mid
