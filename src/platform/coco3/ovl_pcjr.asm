; SPUTM-CoCo - the v2 games' PCjr player (pcjr_player.asm and its tables) as
; an overlay: DRV_PCJR.BIN, linked raw at $8000 and loaded from the game
; disk into block $34 (memmap.h: BLK_PCJR_DRV) at start-up. sound_asm.asm's
; stubs map that block into slot 4 and call this table: +0 detect (the
; GMC's slot + 1, or 0; mutes it), +3 begin, +6 tick, +9 silence.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_gmc_detect     IMPORT
pcjr_begin      IMPORT
pcjr_tick       IMPORT
pcjr_silence    IMPORT

        LBRA    _gmc_detect             ; +0
        LBRA    pcjr_begin              ; +3
        LBRA    pcjr_tick               ; +6
        LBRA    pcjr_silence            ; +9

        ENDSECTION

