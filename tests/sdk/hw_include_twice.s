; n32hw.inc is included by the ROM, by n32sdk.inc and maybe by the game:
; its guard N32HW_INC must make a second include a no-op (16 decision 18)

.include "n32hw.inc"
.include "n32hw.inc"

.text
    li a0, MMAP_VIDEO_RAM
    li a1, HW_VBLANK
    li a2, IO_BASE + IO_SLOT_CARTRIDGE * IO_SLOT_SIZE + CART_STATUS
