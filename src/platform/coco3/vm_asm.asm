; SPUTM-CoCo - small loops of vm.c in 6809 assembly: script timers, finding a
; script's slot, finding objects that share a place. Bank of vm.c
; (Makefile.coco3: E_COMPA0). CMOC calls: arguments as words from 2,S;
; byte results in B; U and Y kept.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

SLOTS           EQU     20              ; vm.h: NUM_SCRIPT_SLOTS
        IFDEF   SCUMM_V3
OBJ_H           EQU     15              ; struct object_code: height_and_actor_dir
        ELSE                            ;  (v3's walk-to point is two words)
OBJ_H           EQU     13
        ENDC

        SECTION code

_vm_timer_next          EXPORT
_vm_find_global_slot    EXPORT
_vm_same_place          EXPORT

_obj_page               IMPORT
_obj_offset             IMPORT
_obj_id                 IMPORT
_res_mapped             IMPORT
_map_ds_heap_page       IMPORT

; uint8_t vm_timer_next(uint8_t slot, uint8_t elapsed, uint8_t *state,
;                       int32_t *timers)
; From `slot` on, adds `elapsed` to each waiting slot's timer; returns the
; first one that reaches 0 (to be woken), or $FF when none is left.
_vm_timer_next
        LDB     3,S
tn_lp   CMPB    #SLOTS
        BHS     tn_none
        LDX     6,S
        LDA     B,X
        CMPA    #2                      ; PROC_STATE_WAITING_FOR_TIMER
        BNE     tn_nx
        LDX     8,S
        ABX
        ABX
        ABX
        ABX                             ; 4 bytes a timer
        LDA     3,X
        ADDA    5,S
        STA     3,X
        BCC     tn_t
        INC     2,X
        BNE     tn_t
        INC     1,X
        BNE     tn_t
        INC     ,X
tn_t    TST     ,X                      ; still negative: still waiting
        BPL     tn_out
tn_nx   INCB
        BRA     tn_lp
tn_none LDB     #$FF
tn_out  RTS

; uint8_t vm_find_global_slot(uint8_t id, uint8_t *state, uint8_t *type,
;                             uint8_t *ids): the first slot in use by the
; global script `id`, or $FF
_vm_find_global_slot
        CLRB
fg_lp   LDX     4,S
        LDA     B,X
        ANDA    #7                      ; PROC_STATE_FREE is 0
        BEQ     fg_nx
        LDX     6,S
        LDA     B,X
        ANDA    #1                      ; PROC_TYPE_GLOBAL
        BEQ     fg_nx
        LDX     8,S
        LDA     B,X
        CMPA    3,S
        BEQ     fg_out
fg_nx   INCB
        CMPB    #SLOTS
        BLO     fg_lp
        LDB     #$FF
fg_out  RTS

; uint8_t vm_same_place(uint8_t i, uint8_t count, const uint8_t *like,
;                       uint16_t id)
; From object `i` on, the first of the room's `count` objects, other than
; `id`, with the position and size of `like` (x, y, width, height: an
; object header's bytes 7, 8 & $7F, 9, OBJ_H >> 3), or $FF. Its page is left
; mapped.
_vm_same_place
        PSHS    U
        LDB     5,S                     ; i
        LDA     #$FF                    ; the page mapped: none known
        PSHS    A,B                     ; 0,S mapped  1,S i
        LDU     10,S                    ; like
sp_lp   LDB     1,S
        CMPB    9,S                     ; count
        BHS     sp_none
        LEAX    _obj_page,PCR
        ABX
        LDA     ,X
        CMPA    ,S
        BEQ     sp_at
        STA     ,S
        TFR     A,B
        CLRA
        PSHS    D
        LBSR    _map_ds_heap_page
        LEAS    2,S
        LDB     1,S
sp_at   LEAX    _obj_offset,PCR
        ABX
        LDB     ,X
        LDX     _res_mapped,PCR
        ABX                             ; -> the object's header
        LDA     7,X
        CMPA    ,U
        BNE     sp_nx
        LDA     9,X
        CMPA    2,U
        BNE     sp_nx
        LDA     8,X
        ANDA    #$7F
        CMPA    1,U
        BNE     sp_nx
        LDA     OBJ_H,X
        LSRA
        LSRA
        LSRA
        CMPA    3,U
        BNE     sp_nx
        LDB     1,S
        CLRA
        ASLB
        ROLA
        LEAX    _obj_id,PCR
        LDD     D,X
        CMPD    12,S                    ; itself
        BEQ     sp_nx
        LDB     1,S
        BRA     sp_out
sp_nx   INC     1,S
        BRA     sp_lp
sp_none LDB     #$FF
sp_out  LEAS    2,S
        PULS    U,PC

        ENDSECTION
