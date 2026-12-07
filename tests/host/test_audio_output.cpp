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

TEST_CASE("Host audio: the queue paces the console frames (10 3.14)", "[host][audio]") {
    // queued before the frame runs: < 2 frames -> 2 console frames, 2-3 frames -> 1, > 3 frames -> 0
    REQUIRE(AUDIO_QUEUE_LOW_FRAMES == 2 * AUDIO_FRAMES_PER_VIDEO_FRAME);
    REQUIRE(AUDIO_QUEUE_HIGH_FRAMES == 3 * AUDIO_FRAMES_PER_VIDEO_FRAME);
    REQUIRE(consoleFramesToRun(-1) == 1);                   // SDL error: one frame, as without sound
    REQUIRE(consoleFramesToRun(0) == 2);
    REQUIRE(consoleFramesToRun(1600 * 4 - 1) == 2);
    REQUIRE(consoleFramesToRun(1600 * 4) == 1);
    REQUIRE(consoleFramesToRun(2400 * 4) == 1);
    REQUIRE(consoleFramesToRun(2400 * 4 + 1) == 0);
}

TEST_CASE("Host audio: the queue stays filled at any display rate", "[host][audio]") {
    // the host loop as vchost runs it: the device takes 48,000 / hz frames per refresh,
    // the console makes 800 per frame; the queue must never run empty once filled
    for (const double hz : {50.0, 59.94, 59.96, 60.0, 60.5, 75.0, 120.0, 144.0}) {
        double queued = 0;
        long frames_run = 0;
        const int refreshes = static_cast<int>(hz * 600);   // 10 minutes
        for (int i = 0; i < refreshes; ++i) {
            const int n = consoleFramesToRun(static_cast<int>(queued) * 4);
            frames_run += n;
            queued += n * 800.0;
            if (i > 10) {
                REQUIRE(queued >= 48000.0 / hz);
            }
            queued -= std::min(queued, 48000.0 / hz);
            REQUIRE(queued <= AUDIO_MAX_QUEUED_FRAMES);
        }
        // the console keeps its own speed: 60 frames per second of sound, whatever the display
        REQUIRE(std::abs(frames_run - 60.0 * 600) <= 4);
    }
}
