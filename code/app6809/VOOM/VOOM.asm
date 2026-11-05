;*******************************************************************************
; VOOM.asm - 6809 side of VOOM, Sprite_tm's Doom E1M1 wireframe renderer, as a
; VXE co-op game. The renderer runs on the STM32 (code/stm32/game/VOOM.c and
; voom_smart.c). Every frame the 6809 reads the stick, asks the STM32 for the next
; frame (RPC) and draws the SmartList it composed. VOOM has no sound.
;
; Two rules from bugs that froze the board (docs/vxe/CONVENTIONS.md, conventions 1
; and 2): `jmp main` right after the header, and the RAM-resident RPC stub
; included last in the file.
;*******************************************************************************
        include "vectrex.i"

        ORG     0
        fcb     "g GCE 2026", $80        ; Required BIOS copyright string
        fdb     music1                   ; BIOS tune
        fcb     $F8, $50, $20, -$56      ; height, width, rel y, rel x
        ; The title is the key for the per-game high score, so keep it non-empty and unique.
        fcb     "VOOM VXE", $80, 0

        jmp     main                     ; explicit, do not rely on fall-through

        setdp   #$d0

        include "vxt/vxt_rpc_macros.asm"
        include "vxt/vxt_input.asm"
; vxt_smart.asm per-game switches - every app must define all three (an undefined
; symbol in an asm6809 `if` is treated as false).
VXT_BLANK_BEFORE_ZERO   equ     1
VXT_BLANK_AT_EXPIRY     equ     1
VXT_MOVEHUGE            equ     1
        include "vxt/vxt_smart.asm"

VXT_RPC_ID_SMART_ADDRS EQU 69           ; engine-level handshake, the same for every app
VXT_RPC_ID_VOOM_FRAME  EQU 77           ; per frame: one VOOM frame
VXT_RPC_ID_VOOM_INIT   EQU 78           ; once per 6809 boot: level and calibration

;-------------------------------------------------------------------------------
main
        VXT_RPC_INIT
        VXT_INPUT_INIT

        ; --- one-shot address publish - identical in every vxt_smart app ---
        ; Publish every entry. An unpublished slot is not zero: it holds whatever the
        ; previous cart left in parmRam, and calling it jumps to a garbage address.
        ldd     #SM_setScale
        std     $7f00
        ldd     #SM_setIntensity
        std     $7f02
        ldd     #SM_recenter
        std     $7f04
        ldd     #SM_startMove_d
        std     $7f06
        ldd     #SM_startDraw_d
        std     $7f08
        ldd     #SM_continue_d
        std     $7f0a
        ldd     #SM_end
        std     $7f0c
        ldd     #SM_startMoveBig_d      ; VOOM's repositions
        std     $7f0e
        ldd     #SM_startDrawBig_d
        std     $7f10
        ldd     #SM_startDrawHuge_d     ; VOOM's line draws
        std     $7f12
        ldd     #SM_setScaleHi
        std     $7f14
        ldd     #SM_startDrawHuge16_d
        std     $7f16
        ldd     #SM_startDraw32_d
        std     $7f18
        ldd     #SM_startMoveHuge_d
        std     $7f1a
        VXT_RPC #VXT_RPC_ID_SMART_ADDRS   ; blocks until the STM32 has stored them

        VXT_RPC #VXT_RPC_ID_VOOM_INIT     ; one-shot: set the level up and read the
                                          ; calibration (not on the frame path)

frame_loop
        jsr     Wait_Recal

        VXT_INPUT_READ  Joy_Digital       ; signed axes -> parmRam[254]/[253]

        VXT_RPC #VXT_RPC_ID_VOOM_FRAME    ; the STM32 runs one VOOM frame into $0800

        ldu     #$0800
        jsr     vxt_smart                 ; play the SmartList

        bra     frame_loop

        include "vxt/vxt_rpc_stub.asm"    ; RAM-resident RPC stub, physically LAST
