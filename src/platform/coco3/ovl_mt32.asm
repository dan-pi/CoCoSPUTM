; SPUTM-CoCo - the v3 games' Roland MT-32 (MIDI Maestro) driver, mt32_player.asm,
; as an overlay: linked on its own at $9000 (DRV_MT32.BIN), loaded only when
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
midi_init       IMPORT
midi_begin      IMPORT
midi_tick       IMPORT
midi_silence    IMPORT

ovl_start
        LBRA    midi_init               ; +0 init
        LBRA    midi_begin              ; +3 begin
        LBRA    midi_tick               ; +6 tick
        LBRA    midi_silence            ; +9 silence

        ENDSECTION
