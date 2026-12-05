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
 * @brief	Tests - host audio output rules (10 3.14, decision 32)
 */

#include <catch2/catch_all.hpp>

#include "audio_output.h"

TEST_CASE("Host audio: the stream is cleared past 4 frames queued (10 3.14)", "[host][audio]") {
    REQUIRE(AUDIO_MAX_QUEUED_FRAMES == 3200);
    REQUIRE(AUDIO_FRAME_BYTES == 4);
    REQUIRE_FALSE(audioQueueTooLong(-1));                   // SDL error: keep the stream
    REQUIRE_FALSE(audioQueueTooLong(0));
    REQUIRE_FALSE(audioQueueTooLong(3200 * 4));
    REQUIRE(audioQueueTooLong(3200 * 4 + 1));
}
