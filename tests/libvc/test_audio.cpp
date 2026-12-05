#include <catch2/catch_all.hpp>

#include "core/constants.h"

using namespace vc;

// 10 step 1: constants of the audio chip (10 3.1-3.6, 3.12, 3.14)
TEST_CASE("Audio: clock and counts (10 3.2, 3.3, 3.12)", "[audio]") {
    REQUIRE( AUDIO_SAMPLE_RATE == 48'000 );
    REQUIRE( CYCLES_PER_SAMPLE == 375 );
    REQUIRE( CYCLES_PER_SAMPLE * AUDIO_SAMPLE_RATE == CPU_FREQUENCY_HZ );
    REQUIRE( CYCLES_PER_FRAME / CYCLES_PER_SAMPLE == 800 );                  // 800 samples per frame
    REQUIRE( AUDIO_FM_VOICES == 8 );
    REQUIRE( AUDIO_SAMPLE_VOICES == 16 );
    REQUIRE( AUDIO_VOICES == 24 );
    REQUIRE( AUDIO_PLAYERS == 4 );
    REQUIRE( AUDIO_OUT_FRAMES == 48'000 );
    REQUIRE( AUDIO_RAM_SIZE == MMAP_ARAM_SIZE );
    REQUIRE( AUDIO_RAM_SIZE == 1024 * 1024 );
}

TEST_CASE("Audio: register page (10 3.4, 3.5)", "[audio]") {
    REQUIRE( IO_AUDIO == 0x0800'4000 );

    REQUIRE( AUDIO_ID == 0x000 );
    REQUIRE( AUDIO_ERROR == 0x004 );
    REQUIRE( AUDIO_MASTER == 0x008 );
    REQUIRE( AUDIO_MUTE == 0x00C );
    REQUIRE( AUDIO_FREE == 0x010 );
    REQUIRE( AUDIO_CLAIM == 0x014 );
    REQUIRE( AUDIO_RELEASE == 0x018 );
    REQUIRE( ECHO_OFFSET == 0x020 );
    REQUIRE( ECHO_LENGTH == 0x024 );
    REQUIRE( ECHO_FEEDBACK == 0x028 );
    REQUIRE( ECHO_WET == 0x02C );

    // players: 4 groups of 0x40 from 0x100
    REQUIRE( AUDIO_PLAYER_BASE == 0x100 );
    REQUIRE( AUDIO_PLAYER_SIZE == 0x40 );
    REQUIRE( PLAY_TRACK == 0x00 );
    REQUIRE( PLAY_ORDER == 0x04 );
    REQUIRE( PLAY_CTL == 0x08 );
    REQUIRE( PLAY_STATUS == 0x0C );
    REQUIRE( PLAY_VOLUME == 0x10 );
    REQUIRE( PLAY_TEMPO == 0x14 );
    REQUIRE( PLAY_MARKER == 0x18 );
    REQUIRE( PLAY_VOICES == 0x1C );
    REQUIRE( AUDIO_PLAYER_BASE + AUDIO_PLAYERS * AUDIO_PLAYER_SIZE == 0x200 );

    // voices: 24 groups of 0x40 from 0x400, up to 0xA00
    REQUIRE( AUDIO_VOICE_BASE == 0x400 );
    REQUIRE( AUDIO_VOICE_SIZE == 0x40 );
    REQUIRE( VOICE_INSTR == 0x00 );
    REQUIRE( VOICE_NOTE == 0x04 );
    REQUIRE( VOICE_VOLUME == 0x08 );
    REQUIRE( VOICE_PAN == 0x0C );
    REQUIRE( VOICE_FLAGS == 0x10 );
    REQUIRE( VOICE_KEY == 0x14 );
    REQUIRE( VOICE_SET == 0x18 );
    REQUIRE( VOICE_STATUS == 0x1C );
    REQUIRE( AUDIO_VOICE_BASE + AUDIO_VOICES * AUDIO_VOICE_SIZE == AUDIO_REGS_END );
    REQUIRE( AUDIO_REGS_END == 0xA00 );
}

TEST_CASE("Audio: error codes and command values (10 3.4-3.6)", "[audio]") {
    REQUIRE( AUDIO_ERR_OK == 0 );
    REQUIRE( AUDIO_ERR_RANGE == 1 );
    REQUIRE( AUDIO_ERR_DATA == 2 );
    REQUIRE( AUDIO_ERR_VOICES == 3 );
    REQUIRE( AUDIO_ERR_OWNER == 4 );
    REQUIRE( AUDIO_ERR_CLAIM == 5 );
    REQUIRE( AUDIO_ERR_VALUE == 6 );
    REQUIRE( AUDIO_ERR_KIND == 7 );

    REQUIRE( AUDIO_MASTER_MAX == 256 );
    REQUIRE( AUDIO_MUTE_FM == 0x1 );
    REQUIRE( AUDIO_MUTE_SAMPLE == 0x2 );
    REQUIRE( AUDIO_MUTE_ECHO == 0x4 );
    REQUIRE( AUDIO_VOICE_MASK == 0x00FF'FFFF );

    REQUIRE( VOICE_KEY_ON == 1 );
    REQUIRE( VOICE_KEY_OFF == 2 );
    REQUIRE( VOICE_KEY_CUT == 3 );
    REQUIRE( PLAY_CTL_PLAY == 1 );
    REQUIRE( PLAY_CTL_STOP == 2 );
    REQUIRE( PLAY_CTL_PAUSE == 3 );
    REQUIRE( PLAY_CTL_RESUME == 4 );
}


//----- 10 step 2: the Audio class (registers, owners, errors, silent output)

#include <vector>

#include "core/audio/audio.h"
#include "core/memory.h"

namespace {

constexpr u32 VOICE(u32 v, u32 reg) { return AUDIO_VOICE_BASE + v * AUDIO_VOICE_SIZE + reg; }
constexpr u32 PLAYER(u32 n, u32 reg) { return AUDIO_PLAYER_BASE + n * AUDIO_PLAYER_SIZE + reg; }

u32 rd(const Audio& a, u32 offset) {
    u32 value = 0xDEAD'BEEF;
    REQUIRE( a.readRegister(offset, 4, value) );
    return value;
}

// a store that must be accepted by the page (no fault); returns the event it raised (0 = none)
u32 wr(Audio& a, Memory& mem, u32 offset, u32 value) {
    u32 event = 0xDEAD'BEEF;
    REQUIRE( a.writeRegister(offset, 4, value, mem, event) );
    return event;
}

bool storeFaults(Audio& a, Memory& mem, u32 offset, u32 size = 4) {
    u32 event = 0;
    return !a.writeRegister(offset, size, 0, mem, event);
}

bool loadFaults(const Audio& a, u32 offset, u32 size = 4) {
    u32 value = 0;
    return !a.readRegister(offset, size, value);
}

u32 errorOf(u32 code, u32 voice = 0xFF) { return code | voice << 8; }

} // namespace

TEST_CASE("Audio: reset values (10 3.4, 3.5, 3.13)", "[audio]") {
    Audio a;
    REQUIRE( rd(a, AUDIO_ID) == AUDIO_ID_VALUE );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );
    REQUIRE( rd(a, AUDIO_MASTER) == 256 );
    REQUIRE( rd(a, AUDIO_MUTE) == 0 );
    REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
    REQUIRE( rd(a, AUDIO_CLAIM) == 0 );
    REQUIRE( rd(a, AUDIO_RELEASE) == 0 );
    REQUIRE( rd(a, ECHO_OFFSET) == 0 );
    REQUIRE( rd(a, ECHO_LENGTH) == 0 );
    REQUIRE( rd(a, ECHO_FEEDBACK) == 0 );
    REQUIRE( rd(a, ECHO_WET) == 0 );
    for (u32 n = 0; n < AUDIO_PLAYERS; n++) {
        CAPTURE(n);
        REQUIRE( rd(a, PLAYER(n, PLAY_TRACK)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_ORDER)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_CTL)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_STATUS)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_VOLUME)) == 256 );
        REQUIRE( rd(a, PLAYER(n, PLAY_TEMPO)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_MARKER)) == 0 );
        REQUIRE( rd(a, PLAYER(n, PLAY_VOICES)) == 0 );
    }
    for (u32 v = 0; v < AUDIO_VOICES; v++) {
        CAPTURE(v);
        REQUIRE( rd(a, VOICE(v, VOICE_INSTR)) == 0 );
        REQUIRE( rd(a, VOICE(v, VOICE_NOTE)) == 0 );
        REQUIRE( rd(a, VOICE(v, VOICE_VOLUME)) == 64 );
        REQUIRE( rd(a, VOICE(v, VOICE_PAN)) == 128 );
        REQUIRE( rd(a, VOICE(v, VOICE_FLAGS)) == 0 );
        REQUIRE( rd(a, VOICE(v, VOICE_KEY)) == 0 );
        REQUIRE( rd(a, VOICE(v, VOICE_SET)) == 0 );
        REQUIRE( rd(a, VOICE(v, VOICE_STATUS)) == 0 );
    }
}

TEST_CASE("Audio: access faults of the register page (10 3.4, I/O rules)", "[audio]") {
    Audio a;
    Memory mem;

    // 32-bit words only
    REQUIRE( loadFaults(a, AUDIO_MASTER, 1) );
    REQUIRE( loadFaults(a, AUDIO_MASTER, 2) );
    REQUIRE( storeFaults(a, mem, AUDIO_MASTER, 1) );
    REQUIRE( storeFaults(a, mem, AUDIO_MASTER, 2) );
    REQUIRE( loadFaults(a, AUDIO_MASTER + 2) );

    // reserved offsets, both ways
    for (u32 off : { 0x01Cu, 0x030u, 0x0FCu, PLAYER(0, 0x20), PLAYER(3, 0x3C), 0x200u, 0x3FCu,
                     VOICE(0, 0x20), VOICE(23, 0x3C), 0xA00u, 0xFFCu }) {
        CAPTURE(off);
        REQUIRE( loadFaults(a, off) );
        REQUIRE( storeFaults(a, mem, off) );
    }

    // page 1 (M) is empty
    REQUIRE( loadFaults(a, IO_PAGE_SIZE) );
    REQUIRE( storeFaults(a, mem, IO_PAGE_SIZE + AUDIO_MASTER) );

    // read-only registers
    for (u32 off : { AUDIO_ID, AUDIO_FREE, PLAYER(1, PLAY_STATUS), PLAYER(1, PLAY_MARKER), PLAYER(1, PLAY_VOICES),
                     VOICE(5, VOICE_STATUS) }) {
        CAPTURE(off);
        REQUIRE( storeFaults(a, mem, off) );
    }
    // a fault changes nothing
    REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );
}

TEST_CASE("Audio: global registers and their checks (10 3.4, 3.6)", "[audio]") {
    Audio a;
    Memory mem;

    wr(a, mem, AUDIO_MASTER, 100);
    REQUIRE( rd(a, AUDIO_MASTER) == 100 );
    wr(a, mem, AUDIO_MASTER, 257);                      // refused, kept
    REQUIRE( rd(a, AUDIO_MASTER) == 100 );
    REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );

    // any store clears AUDIO_ERROR, whatever the value
    wr(a, mem, AUDIO_ERROR, 0x1234);
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );

    wr(a, mem, AUDIO_MUTE, AUDIO_MUTE_FM | AUDIO_MUTE_ECHO);
    REQUIRE( rd(a, AUDIO_MUTE) == 5 );
    wr(a, mem, AUDIO_MUTE, 8);
    REQUIRE( rd(a, AUDIO_MUTE) == 5 );
    REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );

    SECTION("echo buffer: multiples of 4, inside Audio RAM") {
        wr(a, mem, ECHO_OFFSET, 0x8'0000);
        wr(a, mem, ECHO_LENGTH, 0x1'0000);
        REQUIRE( rd(a, ECHO_OFFSET) == 0x8'0000 );
        REQUIRE( rd(a, ECHO_LENGTH) == 0x1'0000 );

        wr(a, mem, AUDIO_ERROR, 0);
        wr(a, mem, ECHO_OFFSET, 0x8'0002);              // not a multiple of 4
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );
        wr(a, mem, ECHO_LENGTH, 6);
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );
        wr(a, mem, ECHO_OFFSET, AUDIO_RAM_SIZE - 0x8000);    // buffer would end past Audio RAM
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_RANGE) );
        wr(a, mem, AUDIO_ERROR, 0);
        wr(a, mem, ECHO_LENGTH, AUDIO_RAM_SIZE);             // 0x8'0000 + 1 MiB is past the end
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_RANGE) );
        REQUIRE( rd(a, ECHO_OFFSET) == 0x8'0000 );
        REQUIRE( rd(a, ECHO_LENGTH) == 0x1'0000 );

        // the last frame of Audio RAM is a valid buffer
        wr(a, mem, ECHO_LENGTH, 0);
        wr(a, mem, ECHO_OFFSET, AUDIO_RAM_SIZE - 4);
        wr(a, mem, ECHO_LENGTH, 4);
        REQUIRE( rd(a, ECHO_OFFSET) == AUDIO_RAM_SIZE - 4 );
        REQUIRE( rd(a, ECHO_LENGTH) == 4 );
    }

    SECTION("echo gains") {
        wr(a, mem, ECHO_FEEDBACK, static_cast<u32>(-128));
        REQUIRE( rd(a, ECHO_FEEDBACK) == static_cast<u32>(-128) );
        wr(a, mem, ECHO_FEEDBACK, 127);
        REQUIRE( rd(a, ECHO_FEEDBACK) == 127 );
        wr(a, mem, ECHO_FEEDBACK, 128);
        REQUIRE( rd(a, ECHO_FEEDBACK) == 127 );
        wr(a, mem, ECHO_FEEDBACK, static_cast<u32>(-129));
        REQUIRE( rd(a, ECHO_FEEDBACK) == 127 );
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );

        wr(a, mem, ECHO_WET, 256);
        REQUIRE( rd(a, ECHO_WET) == 256 );
        wr(a, mem, ECHO_WET, 257);
        REQUIRE( rd(a, ECHO_WET) == 256 );
    }
}

TEST_CASE("Audio: claim and release (10 3.2, 3.4)", "[audio]") {
    Audio a;
    Memory mem;

    // example of 3.2: FM voices 6, 7 and sample voices 20-23
    wr(a, mem, AUDIO_CLAIM, 0x00F0'00C0);
    REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'00C0 );
    REQUIRE( rd(a, AUDIO_FREE) == (0x00FF'FFFF & ~0x00F0'00C0u) );
    REQUIRE( rd(a, VOICE(6, VOICE_STATUS)) == 0x100 );           // owner = game
    REQUIRE( rd(a, VOICE(20, VOICE_STATUS)) == 0x100 );
    REQUIRE( rd(a, VOICE(5, VOICE_STATUS)) == 0 );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );

    SECTION("a claim with one busy voice claims nothing (code 5)") {
        wr(a, mem, AUDIO_CLAIM, 0x0000'0183);                     // 0, 1, 7 (busy), 8
        REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'00C0 );
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_CLAIM, 7) );
    }

    SECTION("bits 24-31 are refused (code 6)") {
        wr(a, mem, AUDIO_CLAIM, 0x0100'0001);
        REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'00C0 );
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );
        wr(a, mem, AUDIO_RELEASE, 0x8000'0040);
        REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'00C0 );
    }

    SECTION("release gives the voices back and clears their blocks") {
        wr(a, mem, VOICE(6, VOICE_VOLUME), 10);
        wr(a, mem, VOICE(6, VOICE_PAN), 0);
        wr(a, mem, VOICE(6, VOICE_INSTR), 0x400);
        wr(a, mem, VOICE(6, VOICE_NOTE), 48);
        wr(a, mem, VOICE(6, VOICE_FLAGS), 1);
        wr(a, mem, AUDIO_RELEASE, 0x0000'0040);
        REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'0080 );
        REQUIRE( rd(a, VOICE(6, VOICE_STATUS)) == 0 );
        REQUIRE( rd(a, VOICE(6, VOICE_VOLUME)) == 64 );
        REQUIRE( rd(a, VOICE(6, VOICE_PAN)) == 128 );
        REQUIRE( rd(a, VOICE(6, VOICE_INSTR)) == 0 );
        REQUIRE( rd(a, VOICE(6, VOICE_NOTE)) == 0 );
        REQUIRE( rd(a, VOICE(6, VOICE_FLAGS)) == 0 );
        REQUIRE( rd(a, AUDIO_ERROR) == 0 );
    }

    SECTION("a release of a voice the game does not own releases nothing (code 4)") {
        wr(a, mem, AUDIO_RELEASE, 0x0000'00C1);                   // 0 is free
        REQUIRE( rd(a, AUDIO_CLAIM) == 0x00F0'00C0 );
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_OWNER, 0) );
    }
}

TEST_CASE("Audio: voice registers are the game's only (10 3.2, 3.4)", "[audio]") {
    Audio a;
    Memory mem;

    // writes to a free voice: code 4 with its number, nothing changed
    for (u32 reg : { VOICE_INSTR, VOICE_NOTE, VOICE_VOLUME, VOICE_PAN, VOICE_FLAGS, VOICE_KEY, VOICE_SET }) {
        CAPTURE(reg);
        wr(a, mem, AUDIO_ERROR, 0);
        wr(a, mem, VOICE(3, reg), 1);
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_OWNER, 3) );
    }
    REQUIRE( rd(a, VOICE(3, VOICE_INSTR)) == 0 );
    REQUIRE( rd(a, VOICE(3, VOICE_NOTE)) == 0 );
    REQUIRE( rd(a, VOICE(3, VOICE_VOLUME)) == 64 );
    REQUIRE( rd(a, VOICE(3, VOICE_PAN)) == 128 );
    REQUIRE( rd(a, VOICE(3, VOICE_FLAGS)) == 0 );

    wr(a, mem, AUDIO_CLAIM, (1u << 3) | (1u << 12));
    wr(a, mem, AUDIO_ERROR, 0);

    // values in range are kept
    wr(a, mem, VOICE(12, VOICE_INSTR), 0x1234);
    wr(a, mem, VOICE(12, VOICE_NOTE), 95 | 0xFF80'0000);         // B-7, fine tune -128
    wr(a, mem, VOICE(12, VOICE_VOLUME), 0);
    wr(a, mem, VOICE(12, VOICE_PAN), 256);
    wr(a, mem, VOICE(12, VOICE_FLAGS), 1);
    REQUIRE( rd(a, VOICE(12, VOICE_INSTR)) == 0x1234 );
    REQUIRE( rd(a, VOICE(12, VOICE_NOTE)) == (95 | 0xFF80'0000) );
    REQUIRE( rd(a, VOICE(12, VOICE_VOLUME)) == 0 );
    REQUIRE( rd(a, VOICE(12, VOICE_PAN)) == 256 );
    REQUIRE( rd(a, VOICE(12, VOICE_FLAGS)) == 1 );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );

    // values out of range: code 6, the register keeps its value
    struct Bad { u32 reg; u32 value; };
    for (Bad bad : { Bad{ VOICE_NOTE, 96 }, Bad{ VOICE_NOTE, 0x80 }, Bad{ VOICE_NOTE, 0x100 }, Bad{ VOICE_VOLUME, 65 },
                     Bad{ VOICE_PAN, 257 }, Bad{ VOICE_FLAGS, 2 }, Bad{ VOICE_KEY, 0 }, Bad{ VOICE_KEY, 4 } }) {
        CAPTURE(bad.reg, bad.value);
        wr(a, mem, AUDIO_ERROR, 0);
        wr(a, mem, VOICE(12, bad.reg), bad.value);
        REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE, 12) );
    }
    REQUIRE( rd(a, VOICE(12, VOICE_NOTE)) == (95 | 0xFF80'0000) );
    REQUIRE( rd(a, VOICE(12, VOICE_VOLUME)) == 0 );
    REQUIRE( rd(a, VOICE(12, VOICE_PAN)) == 256 );
    REQUIRE( rd(a, VOICE(12, VOICE_FLAGS)) == 1 );

    // VOICE_SET on a sample voice: code 7
    wr(a, mem, AUDIO_ERROR, 0);
    wr(a, mem, VOICE(12, VOICE_SET), 0x4000'0003);
    REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_KIND, 12) );

    // VOICE_SET on an FM voice: id and value checked (code 6)
    struct Set { u32 value; bool ok; };
    for (Set set : { Set{ 0x0000'0003, true },  Set{ 0x0000'0004, false },      // op 1 waveform 0-3
                     Set{ 0x0100'000F, true },  Set{ 0x0100'0010, false },      // MUL 0-15
                     Set{ 0x1203'007F, false },                                 // reserved bits 16-23
                     Set{ 0x3303'007F, false },                                 // op 4 TL with reserved bits 16-23
                     Set{ 0x3300'007F, true },  Set{ 0x3300'0080, false },      // op 4 TL 0-127
                     Set{ 0x0A00'0001, true },  Set{ 0x0A00'0002, false },      // op 1 AM 0-1
                     Set{ 0x0B00'0000, false },                                 // id 11 of op 1 does not exist
                     Set{ 0x4000'000C, true },  Set{ 0x4000'000D, false },      // algorithm 0-12
                     Set{ 0x4100'0007, true },  Set{ 0x4100'0008, false },      // feedback 0-7
                     Set{ 0x4200'0007, true },  Set{ 0x4300'0007, true },
                     Set{ 0x4400'0003, true },  Set{ 0x4400'0004, false },      // AMS 0-3
                     Set{ 0x4500'0000, false } }) {
        CAPTURE(set.value);
        wr(a, mem, AUDIO_ERROR, 0);
        wr(a, mem, VOICE(3, VOICE_SET), set.value);
        REQUIRE( rd(a, AUDIO_ERROR) == (set.ok ? 0 : errorOf(AUDIO_ERR_VALUE, 3)) );
    }

    // owner check comes first: a bad value on a free voice is code 4
    wr(a, mem, VOICE(4, VOICE_VOLUME), 1000);
    REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_OWNER, 4) );

    // loads of any voice block are allowed, store-only registers read 0
    REQUIRE( rd(a, VOICE(4, VOICE_KEY)) == 0 );
    REQUIRE( rd(a, VOICE(3, VOICE_SET)) == 0 );
}

TEST_CASE("Audio: player commands without a track (10 3.5)", "[audio]") {
    Audio a;
    Memory mem;

    // stop on a stopped player: accepted, no event
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), PLAY_CTL_STOP) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == 0 );

    // pause on a stopped player, resume on a player that is not paused: code 6, no event
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), PLAY_CTL_PAUSE) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == AUDIO_ERR_VALUE << 8 );
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), PLAY_CTL_RESUME) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == AUDIO_ERR_VALUE << 8 );

    // a bad command: code 6
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), PLAY_CTL_STOP) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == 0 );
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), 0) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == AUDIO_ERR_VALUE << 8 );
    REQUIRE( wr(a, mem, PLAYER(1, PLAY_CTL), 5) == 0 );
    REQUIRE( rd(a, PLAYER(1, PLAY_STATUS)) == AUDIO_ERR_VALUE << 8 );

    // play of something that is not a track: refused, HW_AUDIOn raised, nothing claimed
    wr(a, mem, PLAYER(2, PLAY_TRACK), 0x100);
    REQUIRE( wr(a, mem, PLAYER(2, PLAY_CTL), PLAY_CTL_PLAY) == HW_AUDIO2 );
    REQUIRE( rd(a, PLAYER(2, PLAY_STATUS)) == AUDIO_ERR_DATA << 8 );
    REQUIRE( rd(a, PLAYER(2, PLAY_VOICES)) == 0 );
    REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );

    // a track offset past Audio RAM: code 1
    wr(a, mem, PLAYER(2, PLAY_TRACK), AUDIO_RAM_SIZE);
    REQUIRE( wr(a, mem, PLAYER(2, PLAY_CTL), PLAY_CTL_PLAY) == HW_AUDIO2 );
    REQUIRE( rd(a, PLAYER(2, PLAY_STATUS)) == AUDIO_ERR_RANGE << 8 );

    // track and order registers keep any value; checked at play
    wr(a, mem, PLAYER(0, PLAY_ORDER), 300);
    REQUIRE( rd(a, PLAYER(0, PLAY_ORDER)) == 300 );

    // volume 0-256 (a bad value goes to AUDIO_ERROR, voice field 0xFF)
    wr(a, mem, PLAYER(0, PLAY_VOLUME), 128);
    REQUIRE( rd(a, PLAYER(0, PLAY_VOLUME)) == 128 );
    wr(a, mem, PLAYER(0, PLAY_VOLUME), 257);
    REQUIRE( rd(a, PLAYER(0, PLAY_VOLUME)) == 128 );
    REQUIRE( rd(a, AUDIO_ERROR) == errorOf(AUDIO_ERR_VALUE) );

    // tempo while stopped: ignored
    wr(a, mem, AUDIO_ERROR, 0);
    wr(a, mem, PLAYER(0, PLAY_TEMPO), 125 | 6 << 8);
    REQUIRE( rd(a, PLAYER(0, PLAY_TEMPO)) == 0 );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );
}

TEST_CASE("Audio: silence after reset, one stereo frame per step (10 3.3, 3.14)", "[audio]") {
    Audio a;
    Memory mem;

    for (int i = 0; i < 800; i++) {
        REQUIRE( a.step(mem) == 0 );
    }
    REQUIRE( a.pendingFrames() == 800 );

    std::vector<i16> out(2 * 1000, 0x55);
    REQUIRE( a.takeSamples(out.data(), 1000) == 800 );
    for (int i = 0; i < 1600; i++) {
        REQUIRE( out[i] == 0 );
    }
    REQUIRE( out[1600] == 0x55 );
    REQUIRE( a.pendingFrames() == 0 );
    REQUIRE( a.sampleCount() == 800 );

    // partial reads keep the rest
    for (int i = 0; i < 10; i++) {
        a.step(mem);
    }
    REQUIRE( a.takeSamples(out.data(), 4) == 4 );
    REQUIRE( a.pendingFrames() == 6 );

    // the buffer keeps the newest AUDIO_OUT_FRAMES frames
    for (u32 i = 0; i < AUDIO_OUT_FRAMES + 5; i++) {
        a.step(mem);
    }
    REQUIRE( a.pendingFrames() == AUDIO_OUT_FRAMES );

    a.reset();
    REQUIRE( a.pendingFrames() == 0 );
    REQUIRE( a.sampleCount() == 0 );
}

TEST_CASE("Audio: reset restores every register (10 3.13)", "[audio]") {
    Audio a;
    Memory mem;
    wr(a, mem, AUDIO_MASTER, 3);
    wr(a, mem, AUDIO_MUTE, 7);
    wr(a, mem, AUDIO_CLAIM, 0xFF);
    wr(a, mem, VOICE(0, VOICE_VOLUME), 3);
    wr(a, mem, ECHO_LENGTH, 16);
    wr(a, mem, PLAYER(3, PLAY_VOLUME), 7);
    wr(a, mem, AUDIO_MASTER, 999);
    a.reset();
    REQUIRE( rd(a, AUDIO_MASTER) == 256 );
    REQUIRE( rd(a, AUDIO_MUTE) == 0 );
    REQUIRE( rd(a, AUDIO_FREE) == 0x00FF'FFFF );
    REQUIRE( rd(a, VOICE(0, VOICE_VOLUME)) == 64 );
    REQUIRE( rd(a, ECHO_LENGTH) == 0 );
    REQUIRE( rd(a, PLAYER(3, PLAY_VOLUME)) == 256 );
    REQUIRE( rd(a, AUDIO_ERROR) == 0 );
}
