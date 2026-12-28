; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; gfx_coco.c's data that can't live in its bank
;
; gfx_coco.c keeps its variables in its own bank (banklink --bank-bss),
; except these: the actor colour tables, which actor_cel reads while the
; actor canvases are mapped where the bank was, and num_objects_drawn,
; which the VM (another bank) reads. Slot 0, zeroed at start-up.


        SECTION bss_lo

_actor_remap            EXPORT
_num_objects_drawn      EXPORT
_actor_remap            RMB     256     ; [16][16]: palette p maps colour c
_num_objects_drawn      RMB     1

        ENDSECTION
