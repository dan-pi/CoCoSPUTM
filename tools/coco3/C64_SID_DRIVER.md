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

## Plan for the 6809

A translator (one 6809 sequence per 6502 instruction) rather than a hand
rewrite: 6502 A in A, X and Y in memory bytes; abs,X as `LDX #table; ABX`;
the 6502 carry kept in its own sense by tracking, per instruction, whether
the last carry was a borrow (CMP/SBC: swap BCC/BCS) or a carry; flags after
stores, transfers and pulls restored where a branch reads them. Pointer
pairs used with `(zp),Y` are stored high byte first. The relocation becomes
fixed: the vectors hold the translated routines, the trampoline is an
indirect jump, $48D4 calls the translated handleMusicBuffer; the resource
tables give the C64 sound blob's addresses in the data window.
