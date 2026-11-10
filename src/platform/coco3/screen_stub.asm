; SPUTM-CoCo - the screen helpers cursor_asm.asm uses, for the test programs
; that draw the cursor without the engine's room and actor code
; (actor_asm.asm, room_asm.asm): screens there never scroll.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

scr_xoff_of     EXPORT
scr_open_line   EXPORT
scr_slide       EXPORT
map_save_all    EXPORT
map_restore_all EXPORT

scr_xoff_of
        CLRB                            ; no horizontal offset
scr_open_line
scr_slide
map_save_all
map_restore_all
        RTS                             ; (text_shift: not used by the tests)

        ENDSECTION
