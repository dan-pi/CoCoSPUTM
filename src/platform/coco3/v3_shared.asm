; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; v3 data that code in several banks reaches through a pointer,
; so it has to be in always-mapped memory.


        SECTION code

_native_lfl_disk        EXPORT

_native_lfl_disk        FCB     0,0,0,0,0,0,0,0,0,0     ; v3_lfl_disk (v3_lfl_disk.h)

        ENDSECTION
