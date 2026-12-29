# The C64 SCUMM v1 sound driver (for the xSID port)

Notes from disassembling Maniac Mansion's C64 release (the player's own
disks; nothing from them is in this repository). Tools: `tools/coco3/c64data.py`
reads the disks; py65's disassembler for the code.

## Where the code is

* Side A has a CBM DOS directory: `MANIAC MANSION` (the loader, 10K, $0801)
  and `MM1` (the engine, 38,718 bytes, loaded at $0400, not compressed).
  Zak's disk 1 side A has `BOOT` and `AA` (the engine, 39,938 bytes, $0400).
* The driver core is in `MM1` at $4733-$54C4: code from about $4733, its
  variables and tables up to $54C4. The routines sit at the addresses
  ScummVM's `player_sid.cpp` notes: onTimer $481B, resetSID $48D8,
  resetPlayerState $48F7, initSound $4D0A, stopSound_intern $5093,
  stopMusic_intern $4CAA, swapVars $51A5, and so on.
* The music half is a **code resource**: sound resources 1 and 2 (identical,
  1,471 bytes, length word included) hold 6502 code and two tables. The
  engine finds it through its resource tables ($78E7,X high byte, $792D,X low
  byte, X = resource id; $FEA3 holds the id) and *relocates* by
  self-modifying code ($4C76):
  * `$5490,X` / `$5499,X` (X = 0-8, low / high): a vector table = the
    resource's address + offsets kept at `$547E,X` / `$5487,X`:
    `$00CC, $014D, $03B9, $044B, $03F4, $014F, $04D2, $04FD, $055E`
    (offsets from the resource's first byte, its length word). Vectors 0-6
    are routines (called through the trampoline `JMP $xxxx` at $53CA, whose
    operand $53CB/$53CC is stored first); 7 and 8 are the frequency table's
    low and high bytes (97 each).
  * `$48D5/$48D6`: the operand of `JSR $C14D` at $48D4, patched to the
    resource + $014D = handleMusicBuffer (ScummVM's $33CD).
  * $547C/$547D remember the address relocated for.
  Disassembled at its own address ($7DE2 for its length word), the
  resource holds initMusic at +4 ($7DE6), setupSongFileData at +$44B
  ($822D), buildStepTbl at +$4D2 ($82B4); ScummVM's other numbers ($33CD,
  $36CB) are where some other run had it.
* Outside calls: only that `JSR $C14D` (the patched one).
* Other engine data used: $4814/$4815, $FE71, $FEA1-$FEA3 (scratch and the
  music resource id), zero page $BC/$BD (a pointer: `LDA ($BC),Y`).

## Instructions used (reachable from the entry points, about 1,300)

LDA/LDX/LDY/STA/STX/STY with immediate, absolute, abs,X, abs,Y and
`(zp),Y`; ADC/SBC/AND/ORA/CMP/CPX/BIT; INC/DEC abs,X; INX/INY/DEX; LSR/ROR
abs; PHA/PLA/PHP/PLP; TAX/TAY/TXA/TYA; CLC/SEC; branches including BVC/BVS
(after BIT); JSR/JMP/RTS. A few BRK show where the walk ran into data.

## The 6809 version (both games)

`tools/coco3/sid6502.py` translates the driver at build time from the
player's disks (`C64DISKS`), one 6809 sequence per 6502 instruction
(1,890 reachable), into `sid_drv.asm` for bank 5; `sid_glue.asm` is its C
interface (`sid_player.h`). The generated file is the game's code and
stays in `build/`. Without C64 disks a silent stub is built and the
sounds play as without the xSID. Zak's engine is on disk 1 side A, not on
the two data sides: give it as `C64BOOT=` (`--engine-disk`).

What differs between the games is a layout class in sid6502.py: where the
driver is, its entry points, pointers, resource tables, channel buffers,
and `api`, the few 6809 lines for each call the glue makes (how the
game's engine starts a sound, ticks the driver, asks what's playing).

* 6502 A is A; X and Y are 16-bit words in memory (`LDX sd_rx` then
  `table,X`); B is scratch.
* Flags: a liveness pass (per routine, so a routine returning its result in
  C keeps it only where its callers read it) finds every flag read later;
  where the 6809 code would change one the 6502 leaves alone (V after
  loads, N/Z after stores of another register, the LDX for indexing) the
  old flag is put back. `BIT` is built from its parts when N or V is read.
  `PHP`/`PLP` save what is read after the `PLP`.
* Carry: the 6809's borrow after CMP/SBC is tracked; BCC/BCS swap and the
  sense is changed back only where needed. `BCC x / BCS x` pairs are
  unconditional.
* The data ($475C-$54xx and the whole music resource) is copied into the
  file; absolute addresses become labels in the copy, the (zp),Y pointers
  ($BA, $BC, $BF, $C1, $D4, $D6 pairs) are stored high byte first.
* The relocation is fixed at init (`sd_setup`): the vector table holds the
  translated routines (vectors 7-8 the resource's frequency tables), the
  trampoline is `JSR [sd_tramp]`, the patched `JSR` at $48D4 calls
  handleMusicBuffer. The resource tables hold the blob's sounds at
  $8000-$DFFF (slots 4-6, mapped around each call with the SID's slot).

Checked by `tests/coco3/test_sid.py` against the original run in py65
(`tools/coco3/c64run.py`): every SID write of every sound, in order, and
"playing", tick by tick. All 64 of Maniac Mansion's sounds and all 121 of
Zak's match.

Cost a tick: Maniac Mansion music about 3,300 cycles typically, peaks of
24,000 when it reads new notes. Zak about 8,000 typically (its driver
copies all 25 SID registers and runs every channel each tick; 1,200 with
nothing playing), peaks of 23,000.

Zak's driver has one self-modifying load (`LDA $FFFF,Y` at $3D93, the
sound's address stored into it): a pointer in the translation (`smc`).

## Zak McKracken's driver (a different, older version)

Zak's C64 engine (`AA` on disk 1 side A, loaded at $0400) has its own
player. It is the same family as Maniac Mansion's (the same channel/stream
logic, the same `BIT flag / LSR / BVC` decoding of a step's command bits),
but it was assembled from older source: the code, addresses, variables and
music code resource all differ, so it needs its own translation.

* **Core** at about $3CDF-$4332 in `AA`, variables and tables $4353-$4505.
  (Unlike Maniac Mansion's `MM1` raster IRQ at $167A/$D012=$FA, which has no
  `$02A6` PAL/NTSC check and calls `onTimer` ($481B) once per raster frame,
  Zak's IRQ compensates for PAL 50 Hz; both run at 60 Hz via `psid_tick`
  on the CoCo 3. Because Zak's sound headers/data layout and fixed-$C300
  music resource differ from `MM1`'s, Zak uses its own translated `AA`
  driver with `optimize_zak_sid_copy()` unrolling the $3FEC-$4017 shadow copy.)
  Entry points (from the engine's calls):
  * $4081 init (SID cleared, volume $0F, every channel stopped); from $7F85.
  * $3E52 stopSound (A = id); from $579D/$57CF.
  * $3FCE queue a sound (A = id, up to 10 in $43FB); from $57DD. The engine's
    startSound ($57BC) sets bit 7 of $FC31, calls $3E52 then $3FCE, clears
    the bit.
  * $3FE0 the tick, from the raster IRQ at $1345: it copies a full shadow of
    the SID registers ($439F.., $43DE/$43DF) to $D400-$D418 *every* tick,
    runs the queue when $FC32 is set (calling $3CDF = start a sound), steps
    the channels, and calls the music code at $C395 when $43E8 is set.
    The IRQ calls it once a frame and a second time every 5th frame
    (6 calls per 5 PAL frames = 60 Hz), skipped while $FC31 is non-zero or
    $F0C2 bit 1 is set. On the CoCo: once per 60 Hz interrupt.
  * $4332 stopMusic; from $5E94.
* **Music code resource**: sound 1 (1,078 bytes) is 6502 code assembled for
  a fixed address - its length word at $C300, startMusic at $C304 (A = song
  id; from $57B1), the music step routine at $C395. No relocation.
* **Resource tables**: $7441,X high byte, $74C0,X low byte, $753F,X lock
  count. Resources 3, 4 and 5 are the music's three channel buffers, 45
  bytes each *inside the driver's data* at $4406, $4433, $4460 (the engine
  points the table at them at $04F6). Maniac Mansion does the same with
  $53CD, $53FA, $5427 (MM1 $04D9).
* **Zero page**: pointers $A7/$A8, $A9/$AA, $AC/$AD (used as `(zp),Y`).
* **Sounds**: header byte 4 = $07 marks music (95, 102, 103, 104); for effects
  bits 0-6 are the priority and bit 7 a flag; byte 5 holds the voice/mode
  bits. Not the same layout as Maniac Mansion's. ScummVM has no player for
  Zak's C64 sound, so the only reference is the original code itself, run
  in py65.
* **Cost** (6502 instructions per tick, from py65): Zak effects 190-280
  average, up to 1,200; music about 800 average, up to 2,200 (its full SID
  copy every tick is part of that). Maniac Mansion: music 500-560 average,
  up to 2,600.
