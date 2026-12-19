; n32sdk.inc may be included any number of times, and with n32hw.inc after it:
; its guard SDK_N32SDK_INC and the guards of the files it includes make the
; later includes no-ops (16 3.1)

.include "n32sdk.inc"
.include "n32sdk.inc"
.include "n32hw.inc"

.text
    nop
    li a0, TIME_TICKS_PER_MS
    li a1, SDK_ERR_ASSET
    li a2, SYS_NR_INFO
