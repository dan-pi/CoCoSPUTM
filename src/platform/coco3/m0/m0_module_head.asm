; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; header for the M0 banked test module
;
; Lives in section "modhead", which module.link places at $2000. The jump table holds one LBRA (3 bytes) per entry, in the order of
; m0_module.h. Entry 0 is always the module's init routine.
;
; CMOC initialises globals by running code from the "initgl" sections, and
; only the main program's startup code does that. A module therefore runs
; its own: init zeroes the module's bss, then falls through the initgl code
; gathered between initgl_start and initgl_end, which ends in RTS.

        SECTION modhead

_m0_draw_box    IMPORT
s_bss           IMPORT
l_bss           IMPORT

        LBRA    module_init     ; entry 0: init
        LBRA    _m0_draw_box    ; entry 1

module_init                     ; may use D and X only (CMOC preserves U, Y)
        LDD     #l_bss          ; zero the module's bss
        BEQ     initgl_go
        LDX     #s_bss
@clear  CLR     ,X+
        SUBD    #1
        BNE     @clear
initgl_go
        LBRA    module_initgl

        ENDSECTION

        SECTION initgl_start
module_initgl   EXPORT
module_initgl
        ENDSECTION

        SECTION initgl_end
        RTS
        ENDSECTION
