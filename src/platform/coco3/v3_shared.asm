; SPUTM-CoCo - v3 data that code in several banks reaches through a pointer,
; so it has to be in always-mapped memory.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_native_lfl_disk        EXPORT

_native_lfl_disk        FCB     0,0,0,0,0,0,0,0,0,0     ; v3_lfl_disk (v3_lfl_disk.h)

        ENDSECTION
