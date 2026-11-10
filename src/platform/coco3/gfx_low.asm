; SPUTM-CoCo - gfx_coco.c's data that can't live in its bank
;
; gfx_coco.c keeps its variables in its own bank (banklink --bank-bss),
; except these: the actor colour tables, which actor_cel reads while the
; actor canvases are mapped where the bank was, and num_objects_drawn,
; which the VM (another bank) reads. Slot 0, zeroed at start-up.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION bss_lo

_actor_remap            EXPORT
_num_objects_drawn      EXPORT
_actor_remap            RMB     256     ; [16][16]: palette p maps colour c
_num_objects_drawn      RMB     1

        ENDSECTION
