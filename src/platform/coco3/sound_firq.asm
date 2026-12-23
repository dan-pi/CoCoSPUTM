; SPUTM-CoCo - the sound FIRQ handler (see sound_asm.asm)
;
; One sample per GIME timer interrupt: the next byte of the effect ring to
; the DAC, and one queued byte to the Speech/Sound Cartridge when it has
; been ready long enough; in the v3 builds, one queued MIDI byte to the
; MIDI Maestro when its ACIA is ready. In its own file so that, in the engine, it sits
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
QMASK           EQU     $3F             ; cartridge queue: 64 bytes
ACIA_ST         EQU     $FF6E           ; the MIDI Maestro (SCUMM_V3: MT-32 music)
ACIA_DATA       EQU     $FF6F
MQMASK          EQU     $3F             ; its queue: 64 bytes

        SECTION code

_sound_firq             EXPORT
_sound_music_on         EXPORT
        IFDEF   SCUMM_V3
q_head          EXPORT                  ; the MIDI queue (mt32_player.asm's)
q_tail          EXPORT
queue           EXPORT
        ENDC
        IMPORT  _sound_state
        IMPORT  rd_s
        IMPORT  wr_s
        IMPORT  ring
        IMPORT  q_rd
        IMPORT  _ssc_sel
        IMPORT  q_wr
        IMPORT  ssc_ok

MPAK_SEL        EQU     $FF7F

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
        IFNE    SSC_AY
        LDA     q_rd                    ; anything for the cartridge?
        CMPA    q_wr
        BEQ     firq_out
        LDB     MPAK_SEL
        STB     ssc_back
        LDB     _ssc_sel
        STB     MPAK_SEL                ; the cartridge's slot
        LDB     SSC_PORT
        BPL     firq_busy               ; bit 7 clear: still busy
        INC     ssc_ok
        LDB     ssc_ok
        CMPB    #SSC_SETTLE
        BLO     firq_back
        LDX     #q
        LDB     A,X
        STB     SSC_PORT
        INCA
        ANDA    #QMASK
        STA     q_rd
firq_busy
        CLR     ssc_ok
firq_back
        LDB     ssc_back
        STB     MPAK_SEL
        ENDC
firq_out
        IFDEF   SCUMM_V3
        LDB     q_tail                  ; a MIDI byte for the MT-32, when the
        CMPB    q_head                  ;  MIDI Maestro's ACIA takes one
        BEQ     firq_done
        LDA     ACIA_ST
        BITA    #2
        BEQ     firq_done
        LDX     #queue
        LDA     B,X
        STA     ACIA_DATA
        INCB
        ANDB    #MQMASK
        STB     q_tail
firq_done
        ENDC
        PULS    A,B,X
        RTI
        IFNE    SSC_AY
q               EXPORT
q               RMB     QMASK+1         ; the cartridge queue (in the code: the data is full)
ssc_back        RMB     1
        ENDC

        IFDEF   SCUMM_V3
q_head  RMB     1                       ; (mt32_player.asm fills it)
q_tail  RMB     1
queue   RMB     MQMASK+1
        ENDC

_sound_music_on FCB     0               ; here: code in several banks reads it

        ENDSECTION
