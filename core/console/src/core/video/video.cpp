/* -*- coding: utf-8 -*-
 * vim: filetype=cpp
 *
 * This source file is subject to the MIT License
 * that is bundled with this package in the file LICENSE.txt.
 * It is also available through the Internet at this address:
 * https://opensource.org/license/mit
 *
 * @author	Sebastien LEGRAND
 * @license	MIT License
 *
 * @brief	Virtual Console - Video chip: registers and frame (09 3.3, 3.5)
 */
// program-specific headers
#include "core/video/video.h"
#include "core/memory/memory.h"


namespace vc {

namespace
{

constexpr u32 word(u32 offset) { return offset / 4; }
constexpr u32 bgWord(u32 n, u32 reg) { return word(BG_GROUP_BASE + n * BG_GROUP_SIZE + reg); }

constexpr VideoSize MODES[4] = {
    { VIDEO_MODE0_W, VIDEO_MODE0_H },
    { VIDEO_MODE1_W, VIDEO_MODE1_H },
    { VIDEO_MODE2_W, VIDEO_MODE2_H },
    { VIDEO_MODE3_W, VIDEO_MODE3_H },
};

}

VideoSize videoModeSize(u32 mode)
{
    return MODES[mode & VIDEO_MODE_MASK];
}

u32 videoWriteMask(u32 w)
{
    switch (w) {
        case word(VIDEO_CTRL):      return 0xFF;
        case word(VIDEO_MODE):      return VIDEO_MODE_MASK;
        case word(VIDEO_BACKDROP):  return 0xFFFF;
        case word(GP_KEY):          return 0xFFFF;
        case word(VIEW_POS):        return 0xFFFF'FFFF;
        case word(VIEW_SIZE):       return 0xFFFF'FFFF;
        case word(TEXT_CTRL):       return 0x7F;
        case word(TEXT_FIRST_ROW):  return 0xFFFF'FFFF;
        case word(RASTER_CTRL):     return RASTER_CTRL_EN;
        case word(AFFINE_CTRL):     return AFFINE_CTRL_BG_412 | AFFINE_CTRL_SP_412;
        default:
            break;
    }
    if (w >= word(BG_GROUP_BASE) && w < VIDEO_REG_WORDS) {
        switch ((w - word(BG_GROUP_BASE)) % word(BG_GROUP_SIZE)) {
            case word(BG_CTRL):     return 0xFFF;
            case word(BG_DX):       return 0xFFFF'FFFF;
            case word(BG_DY):       return 0xFFFF'FFFF;
            case word(BG_TILEMAP):  return 0xF;
            case word(BG_AFFINE):   return 0x3F;
            case word(BG_CENTER):   return 0xFFFF'FFFF;
            default:                return 0;
        }
    }
    // VIDEO_ID, VIDEO_STATUS, SPRITE_STATUS, reserved words
    return 0;
}

bool videoAnyLayerOn(const VideoRegs& regs)
{
    if (regs[word(VIDEO_CTRL)] & (VIDEO_CTRL_SP_EN | VIDEO_CTRL_GP_EN)) {
        return true;
    }
    if (regs[word(TEXT_CTRL)] & TEXT_CTRL_EN) {
        return true;
    }
    for (u32 n = 0; n < 4; n++) {
        if (regs[bgWord(n, BG_CTRL)] & BG_CTRL_EN) {
            return true;
        }
    }
    return false;
}

//----- Video

Video::Video()
{
    reset();
}

void Video::reset()
{
    regs_.fill(0);
    regs_[word(GP_KEY)] = GP_KEY_RESET;
    front_ = 0;
    display_mode_ = 0;
    frame_counter_ = 0;
    sprite_status_ = 0;
}

bool Video::readRegister(u32 offset, u32 size, u32& value) const
{
    // 32-bit words only, page 0 only (I/O rules 3, 4; page 1 is empty)
    if (size != 4 || offset >= VIDEO_REG_WORDS * 4) {
        return false;
    }
    const u32 w = word(offset);
    switch (offset) {
        case VIDEO_ID:      value = VIDEO_ID_VALUE; return true;
        case VIDEO_STATUS:  value = front_; return true;
        case SPRITE_STATUS: value = sprite_status_; return true;
        default:
            break;
    }
    if (videoWriteMask(w) == 0) {
        return false;                       // reserved word
    }
    value = regs_[w];
    return true;
}

bool Video::writeRegister(u32 offset, u32 size, u32 value)
{
    if (size != 4 || offset >= VIDEO_REG_WORDS * 4) {
        return false;
    }
    const u32 w = word(offset);
    const u32 mask = videoWriteMask(w);
    if (mask == 0) {
        return false;                       // read-only or reserved: store access fault
    }
    regs_[w] = value & mask;                // reserved bits are written 0
    return true;
}

void Video::vblank(Memory& mem)
{
    // the mode and the target buffer are decided first (09 3.5 step 2.1)
    display_mode_ = regs_[word(VIDEO_MODE)] & VIDEO_MODE_MASK;
    const u32 ctrl = regs_[word(VIDEO_CTRL)];
    u32 target;
    if (ctrl & VIDEO_CTRL_DB) {
        target = front_ ^ 1;
    } else {
        target = (ctrl & VIDEO_CTRL_FB_SEL) ? 1 : 0;
    }

    // with every layer off the chip writes nothing (decision 4)
    sprite_status_ = 0;
    if (videoAnyLayerOn(regs_)) {
        sprite_status_ = videoCompose(mem, regs_, display_mode_, frame_counter_, target ? VRAM_FB_B : VRAM_FB_A);
    }

    front_ = target;
    frame_counter_++;
}

u32 Video::frontBuffer() const
{
    return front_ ? VRAM_FB_B : VRAM_FB_A;
}

} // namespace vc
