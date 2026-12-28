; SPUTM-CoCo - SCUMM adventure game engine for the Tandy Color Computer 3
; Copyright (C) 2026 dan-pi and contributors.
;
; SPDX-License-Identifier: GPL-3.0-only

; MIDI note -> OPL2/3 block << 2 | F-number bits 8-9, F-number
; low byte (made by tools/coco3/adlibsound.py --tables-opl; 49716 Hz)

        SECTION code

adlib_notes     EXPORT
adlib_notes
        FDB     $00AC,$00B7,$00C2,$00CD,$00D9,$00E6,$00F4,$0102
        FDB     $0112,$0122,$0133,$0146,$0159,$016D,$0183,$019A
        FDB     $01B3,$01CC,$01E8,$0205,$0223,$0244,$0267,$028B
        FDB     $02B2,$02DB,$0306,$0334,$0365,$0399,$03CF,$0605
        FDB     $0623,$0644,$0667,$068B,$06B2,$06DB,$0706,$0734
        FDB     $0765,$0799,$07CF,$0A05,$0A23,$0A44,$0A67,$0A8B
        FDB     $0AB2,$0ADB,$0B06,$0B34,$0B65,$0B99,$0BCF,$0E05
        FDB     $0E23,$0E44,$0E67,$0E8B,$0EB2,$0EDB,$0F06,$0F34
        FDB     $0F65,$0F99,$0FCF,$1205,$1223,$1244,$1267,$128B
        FDB     $12B2,$12DB,$1306,$1334,$1365,$1399,$13CF,$1605
        FDB     $1623,$1644,$1667,$168B,$16B2,$16DB,$1706,$1734
        FDB     $1765,$1799,$17CF,$1A05,$1A23,$1A44,$1A67,$1A8B
        FDB     $1AB2,$1ADB,$1B06,$1B34,$1B65,$1B99,$1BCF,$1E05
        FDB     $1E23,$1E44,$1E67,$1E8B,$1EB2,$1EDB,$1F06,$1F34
        FDB     $1F65,$1F99,$1FCF,$1FFF,$1FFF,$1FFF,$1FFF,$1FFF
        FDB     $1FFF,$1FFF,$1FFF,$1FFF,$1FFF,$1FFF,$1FFF,$1FFF

        ENDSECTION
