; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; MIDI note -> YM2413 block << 1 | F-number bit 8, F-number
; (made by tools/coco3/adlibsound.py --tables; YM2413 at 3.579545 MHz)

        SECTION code

adlib_notes     EXPORT
adlib_notes
        FDB     $0056,$005B,$0061,$0067,$006D,$0073,$007A,$0081
        FDB     $0089,$0091,$009A,$00A3,$00AC,$00B7,$00C2,$00CD
        FDB     $00D9,$00E6,$00F4,$0102,$0112,$0122,$0133,$0146
        FDB     $0159,$016D,$0183,$019A,$01B3,$01CC,$01E8,$0302
        FDB     $0312,$0322,$0333,$0346,$0359,$036D,$0383,$039A
        FDB     $03B3,$03CC,$03E8,$0502,$0512,$0522,$0533,$0546
        FDB     $0559,$056D,$0583,$059A,$05B3,$05CC,$05E8,$0702
        FDB     $0712,$0722,$0733,$0746,$0759,$076D,$0783,$079A
        FDB     $07B3,$07CC,$07E8,$0902,$0912,$0922,$0933,$0946
        FDB     $0959,$096D,$0983,$099A,$09B3,$09CC,$09E8,$0B02
        FDB     $0B12,$0B22,$0B33,$0B46,$0B59,$0B6D,$0B83,$0B9A
        FDB     $0BB3,$0BCC,$0BE8,$0D02,$0D12,$0D22,$0D33,$0D46
        FDB     $0D59,$0D6D,$0D83,$0D9A,$0DB3,$0DCC,$0DE8,$0F02
        FDB     $0F12,$0F22,$0F33,$0F46,$0F59,$0F6D,$0F83,$0F9A
        FDB     $0FB3,$0FCC,$0FE8,$0FFF,$0FFF,$0FFF,$0FFF,$0FFF
        FDB     $0FFF,$0FFF,$0FFF,$0FFF,$0FFF,$0FFF,$0FFF,$0FFF

        ENDSECTION
