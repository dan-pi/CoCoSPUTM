; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the screen helpers cursor_asm.asm uses, for the test programs
; that draw the cursor without the engine's room and actor code
; (actor_asm.asm, room_asm.asm): screens there never scroll.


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
