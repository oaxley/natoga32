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
 * @brief	Virtual Console - Audio chip (APU) implementation (10)
 */

// program-specific headers
#include "core/audio/audio.h"
#include "core/memory/memory.h"

// standard library headers
#include <algorithm>


namespace vc {

namespace {

// voice-wide parameters of VOICE_SET: id 0x40 + i
constexpr u32 FM_SET_ALGORITHM = 0x40;
constexpr std::array<u32, 5> FM_VOICE_MAX = { 12, 7, 7, 7, 3 };     // algorithm, feedback, LFO speed, PMS, AMS

constexpr u32 VOICE_NOTE_MAX = 95;
constexpr u32 VOICE_NOTE_MASK = 0x7F;               //< bits 0-6; bits 7-15 must be 0
constexpr u32 VOICE_VOLUME_MAX = 64;
constexpr u32 VOICE_PAN_MAX = 256;
constexpr u32 VOICE_FLAGS_MASK = 0x1;               //< bit 0 = echo send
constexpr u32 VOICE_FLAG_ECHO = 0x1;
constexpr u32 PLAY_VOLUME_MAX = 256;
constexpr u32 ECHO_FEEDBACK_MIN = static_cast<u32>(-128);
constexpr i32 ECHO_FEEDBACK_MAX = 127;
constexpr u32 ECHO_WET_MAX = 256;

} // namespace


u8 audioRead8(const Memory& mem, u32 offset)
{
    return offset < AUDIO_RAM_SIZE ? mem.read8(MMAP_AUDIO_RAM + offset) : 0;
}

u32 audioRead32(const Memory& mem, u32 offset)
{
    u32 value = 0;
    for (u32 i = 0; i < 4; i++) {
        value |= static_cast<u32>(audioRead8(mem, offset + i)) << (8 * i);
    }
    return value;
}


Audio::Audio() :
    out_(2 * static_cast<size_t>(AUDIO_OUT_FRAMES), 0)
{
    reset();
}

void Audio::reset()
{
    error_ = 0;
    master_ = AUDIO_MASTER_MAX;
    mute_ = 0;
    echo_offset_ = 0;
    echo_length_ = 0;
    echo_feedback_ = 0;
    echo_wet_ = 0;
    echo_pos_ = 0;
    for (Voice& voice : voices_) {
        voice = Voice{};
    }
    for (Player& player : players_) {
        player = Player{};
    }
    out_head_ = 0;
    out_count_ = 0;
    samples_ = 0;
    fm_clock_ = FmClockGen{};
}


//----- voices and owners

u32 Audio::ownedMask(VoiceOwner owner) const
{
    u32 mask = 0;
    for (u32 v = 0; v < AUDIO_VOICES; v++) {
        if (voices_[v].owner == owner) {
            mask |= 1u << v;
        }
    }
    return mask;
}

u32 Audio::freeMask() const
{
    return ownedMask(VoiceOwner::Free);
}

void Audio::freeVoice(u32 v)
{
    // the sound stops at once (no release phase), the block goes back to its reset values (10 3.2);
    // the FM LFO keeps running, like the chip-wide LFO of the YM2612
    const u32 lfo = voices_[v].fm.lfoCounter();
    voices_[v] = Voice{};
    voices_[v].fm.setLfoCounter(lfo);
}


//----- registers

bool Audio::readRegister(u32 offset, u32 size, u32& value) const
{
    // 32-bit words only, page 0 only (I/O rules; page 1 is empty)
    if (size != 4 || offset % 4 != 0 || offset >= AUDIO_REGS_END) {
        return false;
    }

    if (offset >= AUDIO_VOICE_BASE) {
        const u32 v = (offset - AUDIO_VOICE_BASE) / AUDIO_VOICE_SIZE;
        const Voice& voice = voices_[v];
        switch ((offset - AUDIO_VOICE_BASE) % AUDIO_VOICE_SIZE) {
            case VOICE_INSTR:  value = voice.instr; return true;
            case VOICE_NOTE:   value = voice.note; return true;
            case VOICE_VOLUME: value = voice.volume; return true;
            case VOICE_PAN:    value = voice.pan; return true;
            case VOICE_FLAGS:  value = voice.flags; return true;
            case VOICE_KEY:
            case VOICE_SET:    value = 0; return true;      // store only
            case VOICE_STATUS:
                value = (voice.sounding() ? 1u : 0u)
                      | static_cast<u32>(voice.owner) << 8
                      | (voice.owner == VoiceOwner::Player ? voice.player << 10 : 0)
                      | (voice.phase() & 3) << 16;
                return true;
            default:           return false;                // reserved words of the group
        }
    }

    if (offset >= AUDIO_PLAYER_BASE) {
        if (offset >= AUDIO_PLAYER_BASE + AUDIO_PLAYERS * AUDIO_PLAYER_SIZE) {
            return false;                                   // 0x200-0x3FF reserved
        }
        const Player& player = players_[(offset - AUDIO_PLAYER_BASE) / AUDIO_PLAYER_SIZE];
        switch ((offset - AUDIO_PLAYER_BASE) % AUDIO_PLAYER_SIZE) {
            case PLAY_TRACK:   value = player.track; return true;
            case PLAY_ORDER:   value = player.order; return true;
            case PLAY_CTL:     value = 0; return true;      // store only
            case PLAY_STATUS:
                value = static_cast<u32>(player.state)
                      | (player.error & 0xFF) << 8
                      | (player.position & 0xFF) << 16
                      | (player.row & 0xFF) << 24;
                return true;
            case PLAY_VOLUME:  value = player.volume; return true;
            case PLAY_TEMPO:   value = player.bpm | player.speed << 8; return true;
            case PLAY_MARKER:  value = player.marker; return true;
            case PLAY_VOICES:  value = player.voices; return true;
            default:           return false;
        }
    }

    switch (offset) {
        case AUDIO_ID:      value = AUDIO_ID_VALUE; return true;
        case AUDIO_ERROR:   value = error_; return true;
        case AUDIO_MASTER:  value = master_; return true;
        case AUDIO_MUTE:    value = mute_; return true;
        case AUDIO_FREE:    value = freeMask(); return true;
        case AUDIO_CLAIM:   value = ownedMask(VoiceOwner::Game); return true;
        case AUDIO_RELEASE: value = 0; return true;
        case ECHO_OFFSET:   value = echo_offset_; return true;
        case ECHO_LENGTH:   value = echo_length_; return true;
        case ECHO_FEEDBACK: value = static_cast<u32>(echo_feedback_); return true;
        case ECHO_WET:      value = echo_wet_; return true;
        default:            return false;                   // reserved
    }
}

bool Audio::writeRegister(u32 offset, u32 size, u32 value, const Memory& mem, u32& event)
{
    event = 0;
    if (size != 4 || offset % 4 != 0 || offset >= AUDIO_REGS_END) {
        return false;
    }

    if (offset >= AUDIO_VOICE_BASE) {
        return writeVoice((offset - AUDIO_VOICE_BASE) / AUDIO_VOICE_SIZE, (offset - AUDIO_VOICE_BASE) % AUDIO_VOICE_SIZE, value, mem);
    }
    if (offset >= AUDIO_PLAYER_BASE) {
        if (offset >= AUDIO_PLAYER_BASE + AUDIO_PLAYERS * AUDIO_PLAYER_SIZE) {
            return false;
        }
        return writePlayer((offset - AUDIO_PLAYER_BASE) / AUDIO_PLAYER_SIZE, (offset - AUDIO_PLAYER_BASE) % AUDIO_PLAYER_SIZE,
                           value, mem, event);
    }

    switch (offset) {
        case AUDIO_ERROR:
            error_ = 0;                                     // any store clears it
            return true;

        case AUDIO_MASTER:
            if (value > AUDIO_MASTER_MAX) {
                setError(AUDIO_ERR_VALUE);
            } else {
                master_ = value;
            }
            return true;

        case AUDIO_MUTE:
            if (value & ~AUDIO_MUTE_MASK) {
                setError(AUDIO_ERR_VALUE);
            } else {
                mute_ = value;
            }
            return true;

        case AUDIO_CLAIM:
        {
            // all or nothing: every voice of the mask must be free (10 3.4)
            if (value & ~AUDIO_VOICE_MASK) {
                setError(AUDIO_ERR_VALUE);
                return true;
            }
            const u32 busy = value & ~freeMask();
            if (busy != 0) {
                setError(AUDIO_ERR_CLAIM, static_cast<u32>(__builtin_ctz(busy)));
                return true;
            }
            for (u32 v = 0; v < AUDIO_VOICES; v++) {
                if (value & (1u << v)) {
                    voices_[v].owner = VoiceOwner::Game;
                }
            }
            return true;
        }

        case AUDIO_RELEASE:
        {
            if (value & ~AUDIO_VOICE_MASK) {
                setError(AUDIO_ERR_VALUE);
                return true;
            }
            const u32 foreign = value & ~ownedMask(VoiceOwner::Game);
            if (foreign != 0) {
                setError(AUDIO_ERR_OWNER, static_cast<u32>(__builtin_ctz(foreign)));
                return true;
            }
            for (u32 v = 0; v < AUDIO_VOICES; v++) {
                if (value & (1u << v)) {
                    freeVoice(v);
                }
            }
            return true;
        }

        case ECHO_OFFSET:
        case ECHO_LENGTH:
        {
            // multiples of 4 (code 6), the buffer inside Audio RAM (code 1); refused = old value kept (10 3.4)
            const u64 new_offset = offset == ECHO_OFFSET ? value : echo_offset_;
            const u64 new_length = offset == ECHO_LENGTH ? value : echo_length_;
            if (value % 4 != 0) {
                setError(AUDIO_ERR_VALUE);
            } else if (new_offset + new_length > AUDIO_RAM_SIZE) {
                setError(AUDIO_ERR_RANGE);
            } else {
                echo_offset_ = static_cast<u32>(new_offset);
                echo_length_ = static_cast<u32>(new_length);
                echo_pos_ = 0;                              // restart at the buffer start (10 3.10)
            }
            return true;
        }

        case ECHO_FEEDBACK:
        {
            // -128..127 as a signed word: 0..127 or 0xFFFF_FF80..0xFFFF_FFFF
            if (value > static_cast<u32>(ECHO_FEEDBACK_MAX) && value < ECHO_FEEDBACK_MIN) {
                setError(AUDIO_ERR_VALUE);
            } else {
                echo_feedback_ = static_cast<i32>(value);
            }
            return true;
        }

        case ECHO_WET:
            if (value > ECHO_WET_MAX) {
                setError(AUDIO_ERR_VALUE);
            } else {
                echo_wet_ = value;
            }
            return true;

        default:
            return false;                                   // AUDIO_ID, AUDIO_FREE: read-only; the rest reserved
    }
}

bool Audio::writeVoice(u32 v, u32 reg, u32 value, const Memory& mem)
{
    Voice& voice = voices_[v];

    // VOICE_STATUS is read-only, the last 8 words are reserved: faults, not chip errors
    if (reg > VOICE_SET) {
        return false;
    }
    // the owner first (code 4), then the value (code 6); a refused store changes nothing (10 3.4)
    if (voice.owner != VoiceOwner::Game) {
        setError(AUDIO_ERR_OWNER, v);
        return true;
    }

    switch (reg) {
        case VOICE_INSTR:
            voice.instr = value;                            // checked at the next key on
            return true;

        case VOICE_NOTE:
            if ((value & 0xFFFF & ~VOICE_NOTE_MASK) != 0 || (value & VOICE_NOTE_MASK) > VOICE_NOTE_MAX) {
                setError(AUDIO_ERR_VALUE, v);
            } else {
                voice.note = value;
                // at the next sample, even while it sounds
                if (isFmVoice(v)) {
                    voice.fm.setNote(value);
                } else {
                    voice.sample.setNote(value);
                }
            }
            return true;

        case VOICE_VOLUME:
            if (value > VOICE_VOLUME_MAX) {
                setError(AUDIO_ERR_VALUE, v);
            } else {
                voice.volume = value;
            }
            return true;

        case VOICE_PAN:
            if (value > VOICE_PAN_MAX) {
                setError(AUDIO_ERR_VALUE, v);
            } else {
                voice.pan = value;
            }
            return true;

        case VOICE_FLAGS:
            if (value & ~VOICE_FLAGS_MASK) {
                setError(AUDIO_ERR_VALUE, v);
            } else {
                voice.flags = value;
            }
            return true;

        case VOICE_KEY:
            switch (value) {
                case VOICE_KEY_ON:
                    keyOn(v, mem);
                    return true;
                case VOICE_KEY_OFF:
                    // FM: release; a sample voice: cut, unless a volume macro has a release point (10 3.8, 3.9)
                    if (isFmVoice(v)) {
                        voice.fm.keyOff();
                        voice.macros.release();
                    } else if (voice.macros.hasReleasingVolume()) {
                        voice.macros.release();
                    } else {
                        voice.sample.cut();
                        voice.macros.clear();
                    }
                    return true;
                case VOICE_KEY_CUT:
                    voice.fm.cut();
                    voice.sample.cut();
                    voice.macros.clear();
                    return true;
                default:
                    setError(AUDIO_ERR_VALUE, v);
                    return true;
            }

        case VOICE_SET:
            writeVoiceSet(voice, v, value);
            return true;

        default:
            return false;
    }
}

void Audio::writeVoiceSet(Voice& voice, u32 v, u32 value)
{
    // FM voices only (code 7); bits 24-31 = id, bits 16-23 reserved, bits 0-15 = value (10 3.4)
    if (!isFmVoice(v)) {
        setError(AUDIO_ERR_KIND, v);
        return;
    }
    const u32 id = value >> 24;
    const u32 field_value = value & 0xFFFF;
    if ((value & 0x00FF'0000) != 0) {
        setError(AUDIO_ERR_VALUE, v);
        return;
    }

    if (id < FM_SET_ALGORITHM) {
        const u32 op = id >> 4;
        const u32 field = id & 0xF;
        if (field >= FmParams::OP_FIELDS || field_value > FM_OP_MAX[field]) {
            setError(AUDIO_ERR_VALUE, v);
            return;
        }
        voice.fm.params().op[op][field] = static_cast<u8>(field_value);
        voice.fm.update();                                  // on the sounding note at once
        return;
    }

    const u32 index = id - FM_SET_ALGORITHM;
    if (index >= FM_VOICE_MAX.size() || field_value > FM_VOICE_MAX[index]) {
        setError(AUDIO_ERR_VALUE, v);
        return;
    }
    FmParams& fm = voice.fm.params();
    u8* const fields[] = { &fm.algorithm, &fm.feedback, &fm.lfo_speed, &fm.pms, &fm.ams };
    *fields[index] = static_cast<u8>(field_value);
    voice.fm.update();
}

void Audio::keyOn(u32 v, const Memory& mem)
{
    // read and check the instrument; a refused key on leaves the voice silent (10 3.4)
    Voice& voice = voices_[v];
    if (isFmVoice(v)) {
        FmParams params;
        const u32 code = readFmPatch(mem, voice.instr, params);
        if (code != AUDIO_ERR_OK) {
            voice.fm.cut();
            voice.macros.clear();
            setError(code, v);
            return;
        }
        // the macros first: their first value is part of the pitch the attack rate sees
        startMacros(voice, v, params.macro_set);
        const MacroOutput& out = voice.macros.output();
        voice.fm.keyOn(params, FmVoice::notePitch128(voice.note), out.pitch128, out.tl);
        return;
    }
    SampleHeader header;
    const u32 code = readSampleHeader(mem, voice.instr, header);
    if (code != AUDIO_ERR_OK) {
        voice.sample.cut();
        voice.macros.clear();
        setError(code, v);
        return;
    }
    voice.sample.keyOn(header, voice.note);
    startMacros(voice, v, header.macro_set);
}

void Audio::startMacros(Voice& voice, u32 v, const MacroSet& set)
{
    // the first value at key on, then one step per 960 samples from it (10 3.9)
    voice.macros.start(set);
    voice.macro_samples = 0;
    applyMacros(voice, v);
}

void Audio::stopVoice(Voice& voice, u32 v)
{
    // silent for good: a volume macro released to 0 (10 3.9)
    if (isFmVoice(v)) {
        voice.fm.cut();
    } else {
        voice.sample.cut();
    }
    voice.macros.clear();
}

void Audio::applyMacros(Voice& voice, u32 v)
{
    const MacroOutput& out = voice.macros.output();
    if (isFmVoice(v)) {
        voice.fm.setMacros(out.pitch128, out.tl);
    } else {
        voice.sample.setMacroPitch(out.pitch128);
    }
}

bool Audio::writePlayer(u32 n, u32 reg, u32 value, const Memory& mem, u32& event)
{
    Player& player = players_[n];
    switch (reg) {
        case PLAY_TRACK:
            player.track = value;                           // checked at play
            return true;

        case PLAY_ORDER:
            player.order = value;
            return true;

        case PLAY_CTL:
            playerCommand(n, value, mem, event);
            return true;

        case PLAY_VOLUME:
            if (value > PLAY_VOLUME_MAX) {
                setError(AUDIO_ERR_VALUE);
            } else {
                player.volume = value;
            }
            return true;

        case PLAY_TEMPO:
        {
            // ignored while stopped: play takes the tempo from the track (10 3.5)
            if (player.state == PlayerState::Stopped) {
                return true;
            }
            const u32 bpm = value & 0xFF;
            const u32 speed = (value >> 8) & 0xFF;
            if ((value & 0xFFFF'0000) != 0 || bpm < 32 || speed < 1 || speed > 31) {
                setError(AUDIO_ERR_VALUE);
            } else {
                player.bpm = bpm;
                player.speed = speed;
            }
            return true;
        }

        default:
            return false;                                   // PLAY_STATUS, MARKER, VOICES: read-only; the rest reserved
    }
}

void Audio::playerCommand(u32 n, u32 command, const Memory& mem, u32& event)
{
    Player& player = players_[n];
    switch (command) {
        case PLAY_CTL_PLAY:
            playTrack(n, mem, event);
            return;

        case PLAY_CTL_STOP:
            // voices cut and freed, state stopped, no event (10 3.5)
            releasePlayerVoices(n);
            player.state = PlayerState::Stopped;
            player.error = AUDIO_ERR_OK;
            return;

        case PLAY_CTL_PAUSE:
            if (player.state != PlayerState::Playing) {
                player.error = AUDIO_ERR_VALUE;
                return;
            }
            player.state = PlayerState::Paused;
            player.error = AUDIO_ERR_OK;
            return;

        case PLAY_CTL_RESUME:
            if (player.state != PlayerState::Paused) {
                player.error = AUDIO_ERR_VALUE;
                return;
            }
            player.state = PlayerState::Playing;
            player.error = AUDIO_ERR_OK;
            return;

        default:
            player.error = AUDIO_ERR_VALUE;
            return;
    }
}

//----- output

u32 Audio::step(Memory& mem)
{
    // the players' ticks run before the sample is mixed (10 3.5)
    u32 ended = 0;
    for (u32 n = 0; n < AUDIO_PLAYERS; n++) {
        if (players_[n].state == PlayerState::Playing && stepPlayer(n, mem)) {
            ended |= 1u << n;
        }
    }
    i32 left = 0;
    i32 right = 0;
    mix(mem, left, right);
    pushFrame(static_cast<i16>(left), static_cast<i16>(right));
    ++samples_;
    return ended;
}

// one output sample, integer only; shifts round toward minus infinity (10 3.3, decision 21)
void Audio::mix(Memory& mem, i32& left, i32& right)
{
    i64 dry_left = 0;
    i64 dry_right = 0;
    i64 echo_left = 0;                  //< the echo input: voices with the echo send flag
    i64 echo_right = 0;
    const FmClock clock = fm_clock_.next();
    for (u32 v = 0; v < AUDIO_VOICES; v++) {
        Voice& voice = voices_[v];
        // a paused player's voices are silent and stay where they are (10 3.5); the FM LFOs always run
        const bool paused = voice.owner == VoiceOwner::Player && players_[voice.player].state == PlayerState::Paused;
        if (!voice.sounding() || paused) {
            if (isFmVoice(v)) {
                voice.fm.clockLfo(clock.ticks);
            }
            continue;
        }
        // a game voice's macros step every 960 samples from its key on (10 3.9)
        if (voice.owner == VoiceOwner::Game && ++voice.macro_samples > MACRO_STEP_SAMPLES) {
            voice.macro_samples = 1;
            voice.macros.step();
            applyMacros(voice, v);
            if (voice.macros.releaseEnded()) {
                stopVoice(voice, v);
                continue;
            }
        }
        // a muted voice still plays (its position moves), it is only left out of the mix
        const i32 raw = isFmVoice(v) ? voice.fm.next(clock) : voice.sample.next(mem);
        const bool muted = (mute_ & (isFmVoice(v) ? AUDIO_MUTE_FM : AUDIO_MUTE_SAMPLE)) != 0;
        if (muted) {
            continue;
        }
        // a volume macro multiplies the voice volume (decision 41)
        const MacroOutput& macro = voice.macros.output();
        const i64 volume = macro.has_volume ? (static_cast<i64>(voice.volume) * macro.volume) >> 6 : voice.volume;
        i64 value = (static_cast<i64>(raw) * volume) >> 6;
        if (voice.owner == VoiceOwner::Player) {
            value = (value * players_[voice.player].volume) >> 8;
        }
        // pan law with full level at the centre (decision 34)
        const i64 gain_left = std::min<i64>(256, 2 * (256 - static_cast<i64>(voice.pan)));
        const i64 gain_right = std::min<i64>(256, 2 * static_cast<i64>(voice.pan));
        const i64 out_left = (value * gain_left) >> 8;
        const i64 out_right = (value * gain_right) >> 8;
        dry_left += out_left;
        dry_right += out_right;
        if (voice.flags & VOICE_FLAG_ECHO) {
            echo_left += out_left;
            echo_right += out_right;
        }
    }
    echo(mem, echo_left, echo_right, dry_left, dry_right);
    // master and clip
    left = static_cast<i32>(std::clamp<i64>((dry_left * master_) >> 8, -32768, 32767));
    right = static_cast<i32>(std::clamp<i64>((dry_right * master_) >> 8, -32768, 32767));
}

void Audio::echo(Memory& mem, i64 in_left, i64 in_right, i64& left, i64& right)
{
    // one stereo delay line in Audio RAM (10 3.10): read the frame, add it wet, store input + feedback
    if (echo_length_ == 0) {
        return;
    }
    const u32 at = MMAP_AUDIO_RAM + echo_offset_ + 4 * echo_pos_;
    const i64 e_left = static_cast<i16>(mem.read16(at));
    const i64 e_right = static_cast<i16>(mem.read16(at + 2));
    if ((mute_ & AUDIO_MUTE_ECHO) == 0) {
        left += (e_left * echo_wet_) >> 8;
        right += (e_right * echo_wet_) >> 8;
    }
    const auto clip16 = [](i64 v) { return static_cast<u16>(static_cast<i16>(std::clamp<i64>(v, -32768, 32767))); };
    mem.write16(at, clip16(in_left + ((e_left * echo_feedback_) >> 7)));
    mem.write16(at + 2, clip16(in_right + ((e_right * echo_feedback_) >> 7)));
    if (++echo_pos_ == echo_length_ / 4) {
        echo_pos_ = 0;
    }
}

void Audio::pushFrame(i16 left, i16 right)
{
    // a full buffer drops its oldest frame (10 3.14)
    const size_t frames = AUDIO_OUT_FRAMES;
    if (out_count_ == frames) {
        out_head_ = (out_head_ + 1) % frames;
        --out_count_;
    }
    const size_t tail = (out_head_ + out_count_) % frames;
    out_[2 * tail] = left;
    out_[2 * tail + 1] = right;
    ++out_count_;
}

size_t Audio::takeSamples(i16* out, size_t max_frames)
{
    const size_t frames = AUDIO_OUT_FRAMES;
    const size_t count = max_frames < out_count_ ? max_frames : out_count_;
    for (size_t i = 0; i < count; i++) {
        const size_t at = (out_head_ + i) % frames;
        out[2 * i] = out_[2 * at];
        out[2 * i + 1] = out_[2 * at + 1];
    }
    out_head_ = (out_head_ + count) % frames;
    out_count_ -= count;
    return count;
}

} // namespace vc
