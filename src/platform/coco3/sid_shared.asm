; SPUTM-CoCo - the xSID's variable that bank 4 sets and bank 5 reads: in
; always-mapped memory.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_psid_blob_block EXPORT

_psid_blob_block FCB    0               ; first block of the C64 sounds, 0 = none

        ENDSECTION
