; SPUTM-CoCo - the v3 games' AdLib (SuperSprite FM+) driver, opll_player.asm,
; as an overlay: linked on its own at $9000 (DRV_ADLIB.BIN), loaded only when
; its hardware is found into block $3E past the object table (offset $1000),
; and called through sound_asm.asm's stubs (block $3E in slot 4 meanwhile).
; Its links into the engine are the engine's own addresses (Makefile: from
; engine.map). This table comes first: init, begin, tick, silence.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.



        SECTION code

ovl_start       EXPORT
adlib_begin     IMPORT
adlib_tick      IMPORT
adlib_silence   IMPORT
adlib_native    IMPORT

ovl_start
        LBRA    no_init                 ; +0 init (nothing to set up)
        LBRA    adlib_begin             ; +3 begin
        LBRA    adlib_tick              ; +6 tick
        LBRA    adlib_silence           ; +9 silence
        LBRA    adlib_native            ; +12 begin, the game's own AdLib resource
no_init RTS

        ENDSECTION
