#include <catch2/catch_all.hpp>

#include <iterator>

#include "core/constants.h"
#include "core/cpu/cpu.h"

using namespace vc;

// check every address and size of 05 3.1-3.5
TEST_CASE("Memory map: 64 MiB of RAM", "[memory]") {
    REQUIRE( MMAP_RAM_SIZE == 64 * 1024 * 1024 );
}

TEST_CASE("Memory map: protected block", "[memory]") {
    REQUIRE( MMAP_ROM_BOOT_LOADER == 0x0000'0000 );
    REQUIRE( MMAP_ROM_SIZE == 2 * 1024 * 1024 );
    REQUIRE( MMAP_ROM_RAM == 0x0020'0000 );
    REQUIRE( MMAP_ROM_RAM_SIZE == 128 * 1024 );
    REQUIRE( MMAP_CART_HEADER == 0x0022'0000 );
    REQUIRE( MMAP_CART_HEADER_SIZE == 64 * 1024 );
    REQUIRE( MMAP_CART_WINDOW == 0x0023'0000 );
    REQUIRE( MMAP_CART_WINDOW_SIZE == 256 * 1024 );
    REQUIRE( MMAP_CARD_RAM == 0x0027'0000 );
    REQUIRE( MMAP_CARD_RAM_SIZE == 192 * 1024 );

    // contiguous, then 384 KiB reserved up to the device memory
    REQUIRE( MMAP_ROM_BOOT_LOADER + MMAP_ROM_SIZE == MMAP_ROM_RAM );
    REQUIRE( MMAP_ROM_RAM + MMAP_ROM_RAM_SIZE == MMAP_CART_HEADER );
    REQUIRE( MMAP_CART_HEADER + MMAP_CART_HEADER_SIZE == MMAP_CART_WINDOW );
    REQUIRE( MMAP_CART_WINDOW + MMAP_CART_WINDOW_SIZE == MMAP_CARD_RAM );
    REQUIRE( MMAP_CARD_RAM + MMAP_CARD_RAM_SIZE == 0x002A'0000 );
}

TEST_CASE("Memory map: kernel stacks in the ROM RAM", "[memory]") {
    REQUIRE( KSTACK_TOP(0) == 0x0020'1000 );
    REQUIRE( KSTACK_TOP(7) == 0x0020'8000 );
}

TEST_CASE("Memory map: device memory", "[memory]") {
    REQUIRE( MMAP_AUDIO_RAM == 0x0030'0000 );
    REQUIRE( MMAP_ARAM_SIZE == 1024 * 1024 );
    REQUIRE( MMAP_VIDEO_RAM == 0x0040'0000 );
    REQUIRE( MMAP_VRAM_SIZE == 4 * 1024 * 1024 );
    REQUIRE( MMAP_FRAMEBUFFER_A == MMAP_VIDEO_RAM );
    REQUIRE( MMAP_AUDIO_RAM + MMAP_ARAM_SIZE == MMAP_VIDEO_RAM );
    REQUIRE( MMAP_VIDEO_RAM + MMAP_VRAM_SIZE == MMAP_HEAP );
}

TEST_CASE("Memory map: game RAM keeps its addresses (05 decision 2)", "[memory]") {
    REQUIRE( MMAP_HEAP == 0x0080'0000 );
    REQUIRE( MMAP_HEAP_SIZE == 8 * 1024 * 1024 );
    REQUIRE( MMAP_BSS == 0x0100'0000 );
    REQUIRE( MMAP_RODATA == 0x0120'0000 );
    REQUIRE( MMAP_DATA == 0x0140'0000 );
    REQUIRE( MMAP_CODE == 0x01A0'0000 );
    REQUIRE( MMAP_HEAP + MMAP_HEAP_SIZE == MMAP_BSS );
    REQUIRE( MMAP_BSS + MMAP_BSS_SIZE == MMAP_RODATA );
    REQUIRE( MMAP_RODATA + MMAP_RODATA_SIZE == MMAP_DATA );
    REQUIRE( MMAP_DATA + MMAP_DATA_SIZE == MMAP_CODE );
    REQUIRE( MMAP_CODE + MMAP_CODE_SIZE == 0x0200'0000 );
}

TEST_CASE("Memory map: thread stacks above .text (05 3.5)", "[memory]") {
    REQUIRE( MMAP_STACK_BASE == MMAP_CODE + MMAP_CODE_SIZE );
    REQUIRE( MMAP_STACK_GUARD_SIZE == 64 * 1024 );
    REQUIRE( MMAP_THREAD_STACK_SIZE == 64 * 1024 );
    REQUIRE( MMAP_STACK_SIZE == 1024 * 1024 );
    REQUIRE( MMAP_STACK_BASE + MMAP_STACK_SIZE == 0x0210'0000 );

    REQUIRE( STACK_BOTTOM(0) == 0x0201'0000 );
    REQUIRE( STACK_TOP(0) == 0x0202'0000 );
    REQUIRE( STACK_BOTTOM(1) == 0x0203'0000 );
    REQUIRE( STACK_TOP(1) == 0x0204'0000 );
    REQUIRE( STACK_BOTTOM(7) == 0x020F'0000 );
    REQUIRE( STACK_TOP(7) == 0x0210'0000 );
    for (int n = 0; n < THREADS_COUNT; ++n) {
        REQUIRE( STACK_TOP(n) - STACK_BOTTOM(n) == MMAP_THREAD_STACK_SIZE );
        REQUIRE( STACK_TOP(n) % 16 == 0 );
    }
}

TEST_CASE("Memory map: I/O region", "[memory]") {
    REQUIRE( IO_BASE == 0x0800'0000 );
    REQUIRE( IO_SIZE == 128 * 1024 );
    REQUIRE( IO_CARTRIDGE == 0x0800'A000 );
}

TEST_CASE("Memory map: ROM RAM layout (05 3.3)", "[memory]") {
    REQUIRE( ROMRAM_KSTACKS == 0x0020'0000 );
    REQUIRE( ROMRAM_STATE == 0x0020'8000 );
    REQUIRE( ROMRAM_STAGING == 0x0020'9000 );
    REQUIRE( ROMRAM_STAGING_SIZE == 16 * 1024 );
    REQUIRE( ROMRAM_CRASH_STACK == 0x0020'D000 );
    REQUIRE( ROMRAM_ZERO == 0x0020'E000 );
    REQUIRE( ROMRAM_SCRATCH == 0x0020'F000 );

    // each part follows the one before it
    REQUIRE( ROMRAM_KSTACKS + ROMRAM_KSTACKS_SIZE == ROMRAM_STATE );
    REQUIRE( ROMRAM_STATE + ROMRAM_STATE_SIZE == ROMRAM_STAGING );
    REQUIRE( ROMRAM_STAGING + ROMRAM_STAGING_SIZE == ROMRAM_CRASH_STACK );
    REQUIRE( ROMRAM_CRASH_STACK + ROMRAM_CRASH_STACK_SIZE == ROMRAM_ZERO );
    REQUIRE( ROMRAM_ZERO + ROMRAM_ZERO_SIZE == ROMRAM_SCRATCH );
    REQUIRE( ROMRAM_SCRATCH + ROMRAM_SCRATCH_SIZE == 0x0021'0000 );
}

TEST_CASE("Memory map: Video RAM layout (05 3.4)", "[memory]") {
    struct Zone { u32 addr; u32 size; };
    const Zone zones[] = {
        { VRAM_FB_A, VRAM_FB_A_SIZE }, { VRAM_FB_B, VRAM_FB_B_SIZE }, { VRAM_GP, VRAM_GP_SIZE },
        { VRAM_SPRITES, VRAM_SPRITES_SIZE }, { VRAM_BG_TILES, VRAM_BG_TILES_SIZE },
        { VRAM_FONTS, VRAM_FONTS_SIZE }, { VRAM_BG_MAPS, VRAM_BG_MAPS_SIZE },
        { VRAM_SPRITE_PAL, VRAM_SPRITE_PAL_SIZE }, { VRAM_BG_PAL, VRAM_BG_PAL_SIZE },
        { VRAM_FONT_PAL, VRAM_FONT_PAL_SIZE }, { VRAM_OAM, VRAM_OAM_SIZE }, { VRAM_TEXT, VRAM_TEXT_SIZE },
        { VRAM_AFFINE, VRAM_AFFINE_SIZE }, { VRAM_RASTER, VRAM_RASTER_SIZE },
    };

    REQUIRE( zones[0].addr == MMAP_VIDEO_RAM );
    for (size_t i = 0; i < std::size(zones); i++) {
        CAPTURE(i);
        REQUIRE( zones[i].addr % 0x1000 == 0 );                         // 4 KiB boundary (05 decision 7)
        if (i > 0) {
            REQUIRE( zones[i].addr >= zones[i - 1].addr + zones[i - 1].size );
        }
    }

    // the layout ends at 0x007B_8FFF, inside the 4 MiB
    REQUIRE( VRAM_RASTER + VRAM_RASTER_SIZE - 1 == 0x007B'8FFF );

    // the three palette parts are contiguous: 8,320 words from VRAM_SPRITE_PAL
    REQUIRE( VRAM_SPRITE_PAL + VRAM_SPRITE_PAL_SIZE == VRAM_BG_PAL );
    REQUIRE( VRAM_BG_PAL + VRAM_BG_PAL_SIZE == VRAM_FONT_PAL );
    REQUIRE( (VRAM_FONT_PAL + VRAM_FONT_PAL_SIZE - VRAM_SPRITE_PAL) / 4 == 8320 );
}

TEST_CASE("Memory map: device IDs and hardware events (05 3.6, 3.8)", "[memory]") {
    const u32 ids[] = { VIDEO_ID_VALUE, DMA_ID_VALUE, AUDIO_ID_VALUE, MPU_ID_VALUE, MC_ID_VALUE, CART_ID_VALUE, INPUT_ID_VALUE };
    const u32 slots[] = { IO_SLOT_VIDEO, IO_SLOT_DMA, IO_SLOT_AUDIO, IO_SLOT_MPU, IO_SLOT_MEMCARD, IO_SLOT_CARTRIDGE, IO_SLOT_INPUTS };
    for (size_t i = 0; i < std::size(ids); i++) {
        CAPTURE(i);
        REQUIRE( slots[i] == i );
        REQUIRE( ids[i] == ((slots[i] + 1) << 16 | 0x0100) );               // code = slot + 1, version 1.0
    }

    // HW_EVENT_FLAG + slot * 0x10 + n
    REQUIRE( HW_VBLANK == HW_EVENT_FLAG + IO_SLOT_VIDEO * 0x10 + 1 );
    REQUIRE( HW_DMA0 == HW_EVENT_FLAG + IO_SLOT_DMA * 0x10 );
    REQUIRE( HW_DMA3 == HW_DMA0 + 3 );
    REQUIRE( HW_AUDIO0 == HW_EVENT_FLAG + IO_SLOT_AUDIO * 0x10 );
    REQUIRE( HW_AUDIO3 == HW_AUDIO0 + 3 );
    REQUIRE( HW_MPU == HW_EVENT_FLAG + IO_SLOT_MPU * 0x10 );
    REQUIRE( HW_MEMCARD == HW_EVENT_FLAG + IO_SLOT_MEMCARD * 0x10 );
}
