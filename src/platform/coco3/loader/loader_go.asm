; SPUTM-CoCo loader: stack switch and the jump into the engine
;
; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.

        SECTION code

_loader_stack   EXPORT
_loader_go      EXPORT

; void loader_stack(void (*fn)(void)): run fn on a stack of the loader's own
; ($5FF0 down, in the block the loader was loaded into); never returns.
_loader_stack
        ORCC    #$50
        LDX     2,S
        LDS     #$5FF0
        JMP     ,X

; void loader_go(uint16_t entry): map the engine's fixed blocks into slots
; 0, 3 and 7 and jump to it with its stack at $0600. Slots 1-2 (the code
; window, where this runs) are left to the engine's first bank call.
_loader_go
        ORCC    #$50
        LDX     2,S
        LDA     #$39
        STA     $FFA0
        LDA     #$3B
        STA     $FFA3
        LDA     #$3F
        STA     $FFA7
        LDS     #$0600
        JMP     ,X

        ENDSECTION
