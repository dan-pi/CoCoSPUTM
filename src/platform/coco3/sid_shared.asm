; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; the xSID's variable that bank 4 sets and bank 5 reads: in
; always-mapped memory.


        SECTION code

_psid_blob_block EXPORT

_psid_blob_block FCB    0               ; first block of the C64 sounds, 0 = none

        ENDSECTION
