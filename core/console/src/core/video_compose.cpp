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
 * @brief	Virtual Console - Video chip: the composer (09 3.1, 3.6-3.10)
 */
// standard library headers
#include <vector>

// program-specific headers
#include "video.h"
#include "memory.h"


namespace vc {

u32 videoCompose(Memory& mem, const VideoRegs& regs, u32 mode, u32 frame_counter, u32 target)
{
    (void)frame_counter;
    const VideoSize size = videoModeSize(mode);
    const u16 backdrop = static_cast<u16>(regs[VIDEO_BACKDROP / 4]);

    auto out = mem.memview<u16>(target, size.width * size.height);
    std::vector<u16> line(size.width);
    for (u32 y = 0; y < size.height; y++) {
        std::fill(line.begin(), line.end(), backdrop);
        std::copy(line.begin(), line.end(), out.begin() + y * size.width);
    }
    return 0;
}

} // namespace vc
