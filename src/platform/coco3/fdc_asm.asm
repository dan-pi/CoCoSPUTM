; CoCoSPUTM - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; floppy sector reads without Disk BASIC (milestone M3)
;
; Drives the CoCo disk controller (WD1773/1793 behind $FF40) directly:
;
;   $FF40 DSKREG  bit 0 drive 0, bit 3 motor, bit 5 double density and
;                 NMI on command end, bit 6 with a drive bit: side 1,
;                 bit 7 halt: the CPU stalls on a data read until the
;                 byte is ready
;   $FF48 command (write) / status (read), $FF49 track, $FF4A sector,
;   $FF4B data
;
; A sector is read the way Disk BASIC does it: halt enabled, then a tight
; LDA $FF4B / STA ,X+ loop that the controller paces byte by byte. When
; the command ends the controller raises INTRQ, which drops the halt and
; (with bit 5 set) fires an NMI; the NMI handler throws away the stacked
; state and resumes after the loop. Interrupts stay masked during a read,
; so sound pauses while a sector comes in (about 8 ms).
;
; Data goes straight into a physical memory block mapped into slot 4
; ($8000-$9FFF); a sector never straddles a block because 8192 is a
; multiple of 256.
;
; C interface (see fdc.h):
;   void fdc_init(void);                 install the NMI handler, restore to track 0
;   (On a 6309 the reads run in 6809 mode: the halted transfer is timed
;   for it, and the disk sets the pace anyway.)
;   uint8_t fdc_read(uint8_t track, uint8_t side, uint8_t sector,
;                    uint8_t block, uint16_t offset);
;                                        0 = ok, else the controller status
;   uint8_t fdc_read_run(uint8_t track, uint8_t side, uint8_t sector,
;                        uint8_t count, uint8_t block, uint16_t offset);
;                                        `count` consecutive sectors of one
;                                        track; sector s goes to
;                                        block:offset + (s - sector) * 256
;                                        (into later blocks as needed).
;                                        They are read in the order they pass
;                                        the head (4:1 interleave), each
;                                        started the moment the last ends, so
;                                        a track takes about a revolution
;   void fdc_motor_off(void);
;   uint16_t mem_sum(uint8_t block, uint16_t offset, uint16_t length);
;                                        sum of `length` bytes from `offset`
;                                        in a block (offset + length up to
;                                        8192), mod 65536
;
; Drives 0 and 1 (fdc_select; fdc_ready says whether the selected one
; turns, before anything reads it: a read from a drive that isn't there
; would never end). Each drive's head position is kept. Untested on real hardware: MAME's controller is the
; reference so far (real-hardware tests are parked).


DSKREG          EQU     $FF40
FDC_CMD         EQU     $FF48
FDC_TRK         EQU     $FF49
FDC_SEC         EQU     $FF4A
FDC_DAT         EQU     $FF4B
MMU_SLOT4       EQU     $FFA4
VEC_NMI         EQU     $FEFD
WIN             EQU     $8000

DRV0            EQU     $01
MOTOR           EQU     $08
DDEN_NMI        EQU     $20
SIDE1           EQU     $40
HALT            EQU     $80
BASE            EQU     DRV0+MOTOR+DDEN_NMI   ; (drive 0's: dsk_base has the drive's)
NODRV           EQU     MOTOR+DDEN_NMI

; The head steps in 6 ms (rate 0) on 80-track drives, which all can, with 15 ms
; for it to settle. If a read fails like that, the drive gets Disk BASIC's 30 ms
; (rate 3), and the read is done again from track 0. 40-track disks may be in
; an old drive: 30 ms from the start.
SLOW            EQU     3
CMD_RESTORE     EQU     $00+SLOW
CMD_SEEK        EQU     $10
CMD_READ        EQU     $80
CMD_WRITE       EQU     $A0
WPRECOMP        EQU     $10             ; DSKREG: write precompensation
        IFNDEF  DISK_TRACKS
DISK_TRACKS     EQU     80
        ENDC
PRECOMP_TRACK   EQU     DISK_TRACKS*22/40 ; from here inwards (Disk BASIC's 22
                                        ;  on 40 tracks, 44 on 80)
WERR_MASK       EQU     $5C             ; write protect, not found, CRC, lost
ERR_MASK        EQU     $1C             ; record not found, CRC, lost data
RETRIES         EQU     5

        SECTION code

        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
        IMPORT  split_on
        IMPORT  split_phase
        IMPORT  split_free
        IMPORT  _split_hoff
        IMPORT  _split_rows
        IMPORT  _split_lag
        IMPORT  _split_free_n
        IMPORT  _video_50hz
GIME_FIRQENR    EQU     $FF93
        ENDC
        ENDC
        IMPORT  _cpu_is_6309            ; platform.c: 1 on a 6309 (native mode)

_fdc_init               EXPORT
_fdc_read               EXPORT
_fdc_read_run           EXPORT
_fdc_motor_off          EXPORT
_fdc_write              EXPORT
_mem_sum                EXPORT
_diskio_sbuf            EXPORT
_diskio_sbuf            EQU     $0010   ; savefs.h
_fdc_status             EXPORT
_fdc_last               EXPORT
_fdc_select             EXPORT
_fdc_ready              EXPORT
_fdc_drive              EXPORT
        IFDEF   COCOSDC_SD
_sdc_read_run           EXPORT
        ENDC

; ---- NMI: end of a controller command -------------------------------------
fdc_nmi
        TST     in_xfer
        BNE     nmi_xfer
        RTI                             ; not ours to handle (seek, restore)
nmi_xfer
        LDA     in_xfer                 ; 1 a read, 2 a write
        CLR     in_xfer
        LDS     nmi_sp                  ; drop the stacked state
        CMPA    #2
        LBEQ    wr_done
        JMP     xfer_done

; ---- fdc_init ----------------------------------------------------------------
_fdc_init
        PSHS    CC
        ORCC    #$50
        LDA     #$7E                    ; JMP fdc_nmi
        STA     VEC_NMI
        LDX     #fdc_nmi
        STX     VEC_NMI+1
        CLR     in_xfer
        CLR     motor_on
        CLR     _fdc_drive
        CLR     sel_drive
        LDA     #$FF                    ; drive 1: where its head is isn't known
        STA     trk_save+1
        LDA     #BASE
        STA     dsk_base
        BSR     motor_up
        CLR     step
        IFLT    DISK_TRACKS-80
        LDA     #SLOW
        STA     step
        ENDC
        BSR     restore
        PULS    CC,PC

; select: the drive asked for (fdc_drive) selected, its head position in the
; controller's track register (the other's kept), motor on.
select
        LDB     _fdc_drive
        CMPB    sel_drive
        BEQ     se_same
        LDX     #trk_save
        LDA     cur_track
        LDB     sel_drive
        STA     B,X
        LDB     _fdc_drive
        STB     sel_drive
        LDA     B,X
        STA     cur_track
        STA     FDC_TRK
        LDA     #NODRV+DRV0
        TSTB
        BEQ     se_d0
        LDA     #NODRV+DRV0*2           ; drive 1
se_d0   STA     dsk_base
se_same LDA     dsk_base
        STA     DSKREG
        RTS

; motor_up: select the drive, motor on; wait for it to spin up if it was
; off; a drive whose head position isn't known yet goes to track 0 first.
motor_up
        BSR     select
        TST     cur_track
        BPL     mu_known
        BSR     restore
mu_known
        TST     motor_on
        BNE     mu_out
        LDA     #1
        STA     motor_on
        LDX     #0                      ; about 0.6 s
mu_wait LEAX    -1,X
        NOP
        BNE     mu_wait
mu_out  RTS

; seek: the head to track A
seek    STA     FDC_DAT
        STA     cur_track
        LDA     #CMD_SEEK
        ORA     step
        BSR     command
        LDX     #3400                   ; about 15 ms
sk_wait LEAX    -1,X
        BNE     sk_wait
        RTS

; restore: the head to track 0
restore LDA     #CMD_RESTORE
        BSR     command
        CLR     cur_track
        RTS

; command: send a type I command (restore, seek) and wait for it to finish.
command
        STA     FDC_CMD
        BSR     settle
cmd_wait
        LDA     FDC_CMD
        BITA    #$01                    ; busy
        BNE     cmd_wait
        RTS

; settle: the controller needs a few microseconds before its status is valid.
settle
        LDB     #16                     ; (enough for a 6309 in native mode too)
st_loop DECB
        BNE     st_loop
        RTS

; ---- fdc_select(drive) / fdc_ready --------------------------------------------
; fdc_select: the drive (0 or 1) the next reads and writes use.
; fdc_ready: 1 if the selected drive has a disk turning: the index hole
; seen passing (status bit 1, after a force interrupt) within about half a
; second, else 0. Nothing is read, the head doesn't move.
_fdc_select
        LDB     3,S
        ANDB    #1
        STB     _fdc_drive
        RTS

_fdc_ready
        PSHS    CC
        ORCC    #$50
        LBSR    select
        LDA     #1
        STA     motor_on
        LDX     #0                      ; spin-up, as motor_up
fr_spin LEAX    -1,X
        NOP
        BNE     fr_spin
        LDA     #$D0                    ; force interrupt: type I status
        STA     FDC_CMD
        LBSR    settle
        CLR     ,-S                     ; transitions seen
        LDA     FDC_CMD
        ANDA    #$02
        STA     ,-S                     ; the index bit as last seen
        LDX     #0                      ; (about 0.5 s at 1.79 MHz)
fr_poll LDA     FDC_CMD
        ANDA    #$02
        CMPA    ,S
        BEQ     fr_next
        STA     ,S
        INC     1,S
fr_next LEAX    -1,X
        BNE     fr_poll
        LDB     1,S
        LEAS    2,S
        CMPB    #2                      ; the hole's start and end, at least
        BHS     fr_yes
        CLRB
        PULS    CC,PC
fr_yes  LDB     #1
        PULS    CC,PC

; ---- fdc_motor_off -----------------------------------------------------------
_fdc_motor_off
        CLR     DSKREG
        CLR     motor_on
        RTS

; ---- fdc_read(track, side, sector, block, offset) ---------------------------
; One sector: the same as a run of one.
; Stack on entry: 0-1 return, 3 track, 5 side, 7 sector, 9 block,
; 10-11 offset.
_fdc_read
        LDD     10,S                    ; offset
        PSHS    D
        LDB     11,S                    ; block (moved by the push)
        PSHS    D
        LDB     #1                      ; count
        PSHS    D
        LDB     13,S                    ; sector
        PSHS    D
        LDB     13,S                    ; side
        PSHS    D
        LDB     13,S                    ; track
        PSHS    D
        LBSR    _fdc_read_run
        LEAS    12,S
        RTS

        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
; split_keep: a scrolled picture is showing: its split (sound_firq.asm) goes on
; through the read, or the whole screen would jump to one offset or the other.
; The timer runs free, from the picture's top to its end and round to the next
; top (the vsync's FIRQ can't be served in time in here), and the FIRQs are let
; in but while a sector's bytes come: there xfer_split looks at the timer.
split_keep
        CLR     keep
        TFR     DP,A
        STA     saved_dp
        LDA     split_on
        BEQ     sp_no
        LDA     _split_hoff
        CMPA    #$80
        BEQ     sp_no
        LDA     #262-256                ; the count from the picture's end to its next
        TST     _video_50hz             ;  top (mod 256: it is under it)
        BEQ     sk_60
        LDA     #312-256
sk_60   SUBA    _split_rows
        SUBA    _split_lag
        STA     _split_free_n
        ANDCC   #$BF
        LDX     #6000                   ; (0.03 s; it comes in 0.017)
sk_sync LDA     split_phase             ; the count to a picture's top has begun
        DECA
        BEQ     sk_on
        LEAX    -1,X
        BNE     sk_sync
        ORCC    #$40
sp_no   RTS
sk_on   INC     split_free              ; (now: this count is followed by the rows')
        LDA     #$20                    ; the timer's FIRQ alone
        STA     GIME_FIRQENR
        STA     keep
        RTS

; The bytes, by the controller's status and not by the halt: 32 us each, 57
; cycles; a round of the loop takes 32, and a switch 20 more. The status ends it
; (a read of it can lose the NMI).
; B: 1 above the picture, 2 in it.
xfer_split
        LDA     _split_free_n           ; from the picture's end to the next top
        TFR     D,Y                     ; (the high byte is what counts)
        LDA     _split_rows             ; and its own rows
        SUBA    _split_lag
        TFR     D,U
        LDB     split_phase
        LDA     #$FF
        TFR     A,DP
        CMPB    #2
        BEQ     xs_in
xs_above
        LDA     <$FF93
        BNE     xs_top
xs_a1   LDA     <$FF48
        BITA    #$02                    ; a byte
        BEQ     xs_a2
        LDA     <$FF4B
        STA     ,X+
        BRA     xs_above
xs_a2   LSRA                            ; still busy
        BCS     xs_above
        BRA     xs_done
xs_top  LDA     >_split_hoff
        STA     <$FF9F
        STY     <$FF95                  ; (the next count; $FF96 is nothing)
        INCB
        BRA     xs_i1
xs_in   LDA     <$FF93
        BNE     xs_end
xs_i1   LDA     <$FF48
        BITA    #$02
        BEQ     xs_i2
        LDA     <$FF4B
        STA     ,X+
        BRA     xs_in
xs_i2   LSRA
        BCS     xs_in
xs_done STB     split_phase
        LDA     saved_dp
        TFR     A,DP
        ANDCC   #$BF
        LBRA    xfer_done
xs_end  LDA     #$80
        STA     <$FF9F
        STU     <$FF95
        DECB
        BRA     xs_a1
        ENDC
        ENDC

; ---- fdc_read_run(track, side, sector, count, block, offset) ----------------
; Stack after PSHS Y,U and PSHS CC: 0 CC, 1-4 Y,U, 5-6 return, 8 track,
; 10 side, 12 sector, 14 count, 16 block, 17-18 offset.
_fdc_read_run
        PSHS    Y,U
        PSHS    CC
        ORCC    #$50
        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
        LBSR    split_keep
        ENDC
        ENDC
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_9
        LDMD    #0                      ; 6809 timing for the halted transfer
cpu9_9
        LBSR    motor_up
rd_seek LDA     8,S                     ; track
        CMPA    cur_track
        BEQ     on_track
        LBSR    seek
on_track
        LDA     dsk_base
        TST     10,S                    ; side
        BEQ     side0
        ORA     #SIDE1
side0   STA     dsk_val
        STA     DSKREG
        LDA     12,S
        STA     first
        ADDA    14,S
        STA     past                    ; first sector not wanted
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     saved4
        LDA     16,S
        STA     base_blk
        LDD     17,S
        STD     base_off
        CLR     status
        LDX     #slot_of                ; start where the first sector sits
        LDB     first
        DECB
        LDB     B,X
        STB     slot
        LDA     #18
        STA     slots_left
next_slot
        LDX     #phys_order
        LDB     slot
        LDA     B,X                     ; sector at this point of the track
        STA     cur_sec
        CMPA    first
        LBLO    skip_slot
        CMPA    past
        LBHS    skip_slot
        SUBA    first                   ; destination: base + (sector - first) * 256
        CLRB
        ADDD    base_off
        PSHS    A
        LSRA
        LSRA
        LSRA
        LSRA
        LSRA
        ADDA    base_blk
        STA     MMU_SLOT4
        PULS    A
        ANDA    #$1F
        ADDD    #WIN
        STD     dest
        LDA     cur_sec
        STA     FDC_SEC
        LDA     #RETRIES
        STA     tries
try
        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
        LDA     keep                    ; (a try again: as without a split)
        BEQ     try_halt
        LDA     tries
        CMPA    #RETRIES
        BNE     try_halt
        ORCC    #$40
        LDA     #CMD_READ
        STA     FDC_CMD
        LBSR    settle
        LDX     dest
        LBRA    xfer_split
try_halt
        ORCC    #$40
        ENDC
        ENDC
        LDA     #CMD_READ
        STA     FDC_CMD
        LBSR    settle
        STS     nmi_sp
        LDA     #1
        STA     in_xfer
        LDA     dsk_val
        ORA     #HALT
        STA     DSKREG
        LDX     dest                    ; not a data read: the halt takes
                                        ; hold before the first LDA (as in
                                        ; Disk BASIC; MAME needs it)
xfer    LDA     FDC_DAT                 ; halted until each byte is ready
        STA     ,X+
        BRA     xfer
xfer_done
        LDA     dsk_val                 ; halt off
        STA     DSKREG
        LDA     FDC_CMD                 ; status (clears INTRQ)
        STA     _fdc_last
        ANDA    #ERR_MASK
        BEQ     skip_slot
        STA     status
        DEC     tries
        BNE     try
        LDA     step                    ; perhaps the drive can't step that fast
        BNE     read_out
        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
        LDA     keep
        BEQ     ro_no
        CLR     keep
        ORCC    #$40                    ; back to the vsync's
        CLR     split_free
        LDA     #$28
        STA     GIME_FIRQENR
ro_no
        ENDC
        ENDC
        LDA     #SLOW
        STA     step
        LDA     saved4
        STA     MMU_SLOT4
        LBSR    restore
        LBRA    rd_seek
skip_slot
        LDA     slot
        INCA
        CMPA    #18
        BLO     sl_ok
        CLRA
sl_ok   STA     slot
        DEC     slots_left
        LBNE    next_slot
read_out
        IFDEF   SPLIT_SCROLL
        IFNDEF  COCOSDC_SD
        LDA     keep
        BEQ     ro_done
        CLR     keep
        ORCC    #$40                    ; back to the vsync's
        CLR     split_free
        LDA     #$28
        STA     GIME_FIRQENR
ro_done
        ENDC
        ENDC
        LDA     saved4
        STA     MMU_SLOT4
        TST     _cpu_is_6309            ; 6309 code on a 6309
        LBEQ    cpu9_10
        LDMD    #1                      ; back to native mode
cpu9_10
        LDB     status
        CLRA
        PULS    CC
        PULS    Y,U,PC

; ---- fdc_write(track, side, sector, block, offset) -------------------------
; One sector from physical memory, the same way round as a read: halt
; enabled, a tight LDA ,X+ / STA $FF4B loop paced by the controller, the
; NMI at the end of the command. Write precompensation from track 22.
; Returns 0, or the controller status ($40: the disk is write-protected).
; Stack after PSHS Y,U and PSHS CC: 0 CC, 1-4 Y,U, 5-6 return, 8 track,
; 10 side, 12 sector, 14 block, 15-16 offset.
_fdc_write
        PSHS    Y,U
        PSHS    CC
        ORCC    #$50
        TST     _cpu_is_6309
        BEQ     wr_m
        LDMD    #0                      ; 6809 timing for the transfer
wr_m    LBSR    motor_up
        LDA     8,S                     ; seek
        CMPA    cur_track
        BEQ     wr_on
        LBSR    seek
wr_on   LDA     dsk_base
        TST     10,S
        BEQ     wr_s0
        ORA     #SIDE1
wr_s0   LDB     8,S
        CMPB    #PRECOMP_TRACK
        BLO     wr_np
        ORA     #WPRECOMP
wr_np   STA     dsk_val
        STA     DSKREG
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        STA     saved4
        LDA     14,S
        STA     MMU_SLOT4
        LDD     15,S
        ANDA    #$1F
        ADDD    #WIN
        STD     dest
        LDA     12,S
        STA     FDC_SEC
        CLR     status
        LDA     #RETRIES
        STA     tries
wr_try  LDA     #CMD_WRITE
        STA     FDC_CMD
        LBSR    settle
        STS     nmi_sp
        LDA     #2
        STA     in_xfer
        LDA     dsk_val
        ORA     #HALT
        STA     DSKREG
        LDX     dest
wr_xfer LDA     ,X+                     ; halted until the controller wants it
        STA     FDC_DAT
        BRA     wr_xfer
wr_done
        LDA     dsk_val                 ; halt off
        STA     DSKREG
        LDA     FDC_CMD
        STA     _fdc_last
        ANDA    #WERR_MASK
        BEQ     wr_ok
        STA     status
        BITA    #$40                    ; write-protected: no point retrying
        BNE     wr_out
        DEC     tries
        BNE     wr_try
        BRA     wr_out
wr_ok   CLR     status
wr_out  LDA     saved4
        STA     MMU_SLOT4
        TST     _cpu_is_6309
        BEQ     wr_m2
        LDMD    #1
wr_m2   LDB     status
        CLRA
        PULS    CC
        PULS    Y,U,PC

; ---- mem_sum(block, offset, length) -------------------------------------------
; Stack after PSHS Y,U, PSHS CC and PSHS A: 9 block, 10-11 offset,
; 12-13 length.
_mem_sum
        PSHS    Y,U
        PSHS    CC
        ORCC    #$50
        LDA     MMU_SLOT4
        IFDEF   XRAM_SAFE
        ANDA    #$3F                    ; bits 6-7 read as junk past 512K
        ENDC
        ANDA    #$3F
        PSHS    A
        LDA     9,S
        STA     MMU_SLOT4
        LDX     #WIN
        LDD     10,S
        LEAX    D,X                     ; start
        LDD     12,S
        LEAY    D,X                     ; end
        STY     sum_end
        LDU     #0
        CMPX    sum_end
        BEQ     ms_done
ms_loop LDB     ,X+
        CLRA
        LEAU    D,U
        CMPX    sum_end
        BNE     ms_loop
ms_done PULS    A
        STA     MMU_SLOT4
        TFR     U,D
        PULS    CC
        PULS    Y,U,PC
; Disk BASIC's 4:1 interleave (and MAME's JVC layout): the sector at each
; point of the track, and where each sector sits.
phys_order
        FCB     1,6,11,16,3,8,13,18,5,10,15,2,7,12,17,4,9,14
slot_of
        FCB     0,11,4,15,8,1,12,5,16,9,2,13,6,17,10,3,14,7

        IFDEF   COCOSDC_SD
; ---- sdc_read_run(lsn_lo, lsn_hi, count, block, offset) ---------------------
; Read `count` (1..255) consecutive 256-byte sectors from Drive 0 starting at
; 24-bit LSN (lsn_hi:lsn_lo) via CoCoSDC Command Mode ($FF40=$43, $FF48=$80).
; Stack after PSHS Y,U and PSHS A (saved4): 0 saved4, 1-4 Y,U, 5-6 return,
; 7-8 lsn_lo, 10 lsn_hi, 12 count, 14 block, 15-16 offset.
_sdc_read_run
        PSHS    Y,U
        LDA     MMU_SLOT4
        ANDA    #$3F
        PSHS    A
        LDA     #$43
        STA     DSKREG                  ; CoCoSDC command mode
sdc_next
        TST     12,S
        BEQ     sdc_ok
sdc_w0  LDA     FDC_CMD
        BITA    #$01                    ; BUSY
        BNE     sdc_w0
        LDD     15,S                    ; offset
        TFR     A,B
        LSRB
        LSRB
        LSRB
        LSRB
        LSRB
        ADDB    14,S                    ; block + (offset >> 13)
        STB     MMU_SLOT4
        ANDA    #$1F
        ORA     #$80                    ; WIN + (offset & $1FFF)
        LDB     16,S
        TFR     D,X
        LDA     10,S                    ; lsn_hi
        STA     FDC_TRK                 ; $FF49
        LDD     7,S                     ; lsn_lo
        STD     FDC_SEC                 ; $FF4A-$FF4B
        LDA     #$80                    ; Read Logical Sector, Drive 0
        STA     FDC_CMD                 ; $FF48
        LBSR    settle
sdc_poll
        LDA     FDC_CMD
        BITA    #$80                    ; FAILED
        BNE     sdc_err
        BITA    #$02                    ; READY
        BNE     sdc_xfer
        BITA    #$01                    ; BUSY
        BNE     sdc_poll
        BRA     sdc_err
sdc_xfer
        LDY     #128
sdc_lp  LDD     FDC_SEC                 ; $FF4A-$FF4B (16-bit data port)
        STD     ,X++
        LEAY    -1,Y
        BNE     sdc_lp
        LDD     7,S                     ; advance 24-bit LSN
        ADDD    #1
        STD     7,S
        BCC     sdc_nc
        INC     10,S
sdc_nc  INC     15,S                    ; offset += 256
        DEC     12,S
        BNE     sdc_next
sdc_ok  CLRB
        BRA     sdc_out
sdc_err LDB     #1
sdc_out CLR     DSKREG                  ; exit CoCoSDC command mode
        PULS    A
        STA     MMU_SLOT4
        PULS    Y,U,PC
        ENDC

        ENDSECTION

        SECTION bss
in_xfer         RMB     1
keep            RMB     1               ; the split goes on through this read
saved_dp        RMB     1
nmi_sp          RMB     2
motor_on        RMB     1
step            RMB     1               ; the step rate (0: 6 ms, 3: 30 ms)
cur_track       RMB     1               ; (the selected drive's; $FF not known)
trk_save        RMB     2               ; each drive's, while the other is selected
sel_drive       RMB     1
dsk_base        RMB     1               ; DSKREG: the drive's bit, motor, NMI
_fdc_drive      RMB     1
dsk_val         RMB     1
saved4          RMB     1
dest            RMB     2
tries           RMB     1
status          RMB     1
cur_sec         RMB     1
first           RMB     1
past            RMB     1
base_blk        RMB     1
base_off        RMB     2
slot            RMB     1
slots_left      RMB     1
_fdc_status     EQU     status
_fdc_last       RMB     1
sum_end         RMB     2
        ENDSECTION
