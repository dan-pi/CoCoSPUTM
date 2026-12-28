; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the v2 games' PCjr player (pcjr_player.asm and its tables) as
; an overlay: DRV_PCJR.BIN, linked raw at $8000 and loaded from the game
; disk into block $34 (memmap.h: BLK_PCJR_DRV) at start-up. sound_asm.asm's
; stubs map that block into slot 4 and call this table: +0 detect (the
; GMC's slot + 1, or 0; mutes it), +3 begin, +6 tick, +9 silence.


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

