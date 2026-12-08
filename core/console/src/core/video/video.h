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
 * @brief	Virtual Console - Video chip (09)
 */
#pragma once

// standard library headers
#include <array>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"


namespace vc {

class Memory;

// number of words of the register page that hold registers: 0x000-0x0BF (09 3.3)
constexpr u32 VIDEO_REG_WORDS = (BG_GROUP_BASE + 4 * BG_GROUP_SIZE) / 4;

// the register words, indexed by offset / 4. The raster table targets them by this index (09 3.4)
using VideoRegs = std::array<u32, VIDEO_REG_WORDS>;

// width and height of a screen mode, 0-3 (09 decision 37)
struct VideoSize
{
    u32 width;
    u32 height;
};
VideoSize videoModeSize(u32 mode);

class Video
{
public:
    Video();

    /// Registers as in 09 3.3, buffer A shown, mode 0, frame counter 0
    void reset();

    /// Load / store of `size` bytes at `offset` of the video I/O slot; false = access fault (09 3.3)
    bool readRegister(u32 offset, u32 size, u32& value) const;
    bool writeRegister(u32 offset, u32 size, u32 value);

    /// End of a frame: latch the mode, compose the target buffer if a layer is on, show it (09 3.5)
    void vblank(Memory& mem);

    /// Address of the buffer shown now (FRONT) and the size of the display mode
    u32 frontBuffer() const;
    u32 width() const { return videoModeSize(display_mode_).width; }
    u32 height() const { return videoModeSize(display_mode_).height; }

    /// Number of vblanks since the reset (text blink, 09 3.10)
    u32 frameCounter() const { return frame_counter_; }

    /// The registers as the CPU wrote them
    const VideoRegs& registers() const { return regs_; }

private:
    VideoRegs regs_ = {};
    u32 front_ = 0;                 //< VIDEO_STATUS.FRONT: 0 = A, 1 = B
    u32 display_mode_ = 0;          //< VIDEO_MODE latched at the last vblank
    u32 frame_counter_ = 0;
    u32 sprite_status_ = 0;         //< result of the last composition
};

// true when a register word holds a layer enable bit that is set: the chip composes (09 3.5)
bool videoAnyLayerOn(const VideoRegs& regs);

// write mask of a register word, 0 for a read-only or reserved word (09 3.3)
u32 videoWriteMask(u32 word);

// compose a picture of the given size into the buffer at `target`; returns SPRITE_STATUS (video_compose.cpp)
u32 videoCompose(Memory& mem, const VideoRegs& regs, u32 mode, u32 frame_counter, u32 target);

} // namespace vc
