; SPUTM-CoCo - the sound FIRQ handler (see sound_asm.asm)
;
; One sample per GIME timer interrupt: the next byte of the effect ring to
; the DAC, and one queued byte to the Speech/Sound Cartridge when it has
; been ready long enough. In its own file so that, in the engine, it sits
; in always-mapped memory while the rest of the player is in a code bank.
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

DAC             EQU     $FF20
SSC_PORT        EQU     $FF7E
SSC_SETTLE      EQU     2               ; ready this many interrupts before a byte
GIME_FIRQENR    EQU     $FF93
SILENCE         EQU     $82
QMASK           EQU     $7F             ; cartridge queue: 128 bytes

        SECTION code

_sound_firq             EXPORT
        IMPORT  _sound_state
        IMPORT  rd_s
        IMPORT  wr_s
        IMPORT  ring
        IMPORT  q_rd
        IMPORT  q_wr
        IMPORT  ssc_ok
        IFNE    SSC_MUSIC
        IMPORT  q
        ENDC

; ---- FIRQ: one sample -------------------------------------------------------
_sound_firq
        PSHS    A,B,X
        LDB     GIME_FIRQENR            ; acknowledge
        LDA     _sound_state
        BEQ     firq_ssc                ; no effect: leave the DAC alone
        LDB     rd_s
        CMPB    wr_s
        BEQ     firq_empty              ; nothing queued: hold silence
        LDX     #ring+128
        LDB     B,X
        STB     DAC
        INC     rd_s
        BRA     firq_ssc
firq_empty
        LDB     #SILENCE
        STB     DAC
firq_ssc
        IFNE    SSC_MUSIC
        LDA     q_rd                    ; anything for the cartridge?
        CMPA    q_wr
        BEQ     firq_out
        LDB     SSC_PORT
        BPL     firq_busy               ; bit 7 clear: still busy
        INC     ssc_ok
        LDB     ssc_ok
        CMPB    #SSC_SETTLE
        BLO     firq_out
        LDX     #q
        LDB     A,X
        STB     SSC_PORT
        INCA
        ANDA    #QMASK
        STA     q_rd
firq_busy
        CLR     ssc_ok
        ENDC
firq_out
        PULS    A,B,X
        RTI

        ENDSECTION
