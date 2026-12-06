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
 * @brief	Virtual Console - Audio chip (APU): 8 FM + 16 sample voices, 4 players, mixer, echo (10)
 */
#pragma once

// standard library headers
#include <array>
#include <vector>

// program-specific headers
#include "vc/types.h"
#include "core/constants.h"
#include "core/audio/fm_voice.h"
#include "core/audio/player.h"
#include "core/audio/sample_voice.h"


namespace vc {

class Memory;

constexpr u32 AUDIO_FM_MASK = (1u << AUDIO_FM_VOICES) - 1;     //< voices 0-7
constexpr u32 VOICE_VOLUME_RESET = 64;

/// Voices 0-7 are FM, 8-23 sample voices (10 3.2)
inline bool isFmVoice(u32 v) { return v < AUDIO_FM_VOICES; }

// owner of a voice (VOICE_STATUS bits 8-9, 10 3.2)
enum class VoiceOwner : u32 { Free = 0, Game = 1, Player = 2 };

class Audio
{
public:
    Audio();

    /// Every voice free and silent, players stopped, registers at their reset values,
    /// sample counter 0, output buffer empty (10 3.13)
    void reset();

    /// Load of `size` bytes at `offset` of the audio slot; false = load access fault (10 3.4)
    bool readRegister(u32 offset, u32 size, u32& value) const;

    /// Store of `size` bytes at `offset`; false = store access fault. A refused value is not a fault:
    /// it sets a code (10 3.6). `event` is set to HW_AUDIOn when a play of player n was refused, else 0
    bool writeRegister(u32 offset, u32 size, u32 value, const Memory& mem, u32& event);

    /// Produce one stereo output sample (10 3.3, 3.12). Returns a mask of the players whose track
    /// ended at this sample (bit n = HW_AUDIOn to raise)
    u32 step(Memory& mem);

    /// Copy up to `max_frames` stereo frames (L, R interleaved) into `out` and remove them;
    /// returns the number of frames copied (10 3.14)
    size_t takeSamples(i16* out, size_t max_frames);

    /// Stereo frames waiting in the output buffer
    size_t pendingFrames() const { return out_count_; }

    /// Samples produced since the reset
    u64 sampleCount() const { return samples_; }

    /// True while player n is stopped: the done condition of HW_AUDIOn (10 3.11)
    bool playerStopped(u32 n) const { return players_[n].state == PlayerState::Stopped; }

    /// Channel c of player n's track (debug and tests)
    const TrackChannel& trackChannel(u32 n, u32 c) const { return players_[n].song.channels[c]; }

    /// The macros of voice v (debug and tests)
    const MacroRunner& voiceMacros(u32 v) const { return voices_[v].macros; }

    /// The step of sample voice v, 32.32 frames per output sample (debug and tests)
    u64 voiceStep(u32 v) const { return voices_[v].sample.step(); }

private:
    enum class PlayerState : u32 { Stopped = 0, Playing = 1, Paused = 2 };

    struct Voice
    {
        // registers
        u32 instr = 0;
        u32 note = 0;               //< note bits 0-6, fine tune bits 16-31
        u32 volume = VOICE_VOLUME_RESET;
        u32 pan = 128;
        u32 flags = 0;

        // state
        VoiceOwner owner = VoiceOwner::Free;
        u32 player = 0;             //< owning player when owner = Player
        FmVoice fm;                 //< FM voices: patch copy, operators, LFO
        SampleVoice sample;         //< sample voices: playback state
        MacroRunner macros;         //< the instrument's macros (10 3.9)
        u32 macro_samples = 0;      //< game voice: samples since the last macro step

        // only one of the two ever sounds: FM on voices 0-7, sample on 8-23
        bool sounding() const { return fm.sounding() || sample.sounding(); }
        u32 phase() const { return fm.sounding() ? fm.envelopePhase() : sample.loopState(); }
    };

    struct Player
    {
        u32 track = 0;
        u32 order = 0;
        PlayerState state = PlayerState::Stopped;
        u32 error = 0;
        u32 position = 0;           //< current order position
        u32 row = 0;
        u32 volume = 256;
        u32 bpm = 0;
        u32 speed = 0;
        u32 marker = 0;
        u32 voices = 0;             //< mask of the voices it owns
        TrackState song;            //< the track being played
    };

    // global registers
    u32 error_ = 0;
    u32 master_ = AUDIO_MASTER_MAX;
    u32 mute_ = 0;
    u32 echo_offset_ = 0;
    u32 echo_length_ = 0;
    i32 echo_feedback_ = 0;
    u32 echo_wet_ = 0;
    u32 echo_pos_ = 0;              //< frame position in the echo buffer

    std::array<Voice, AUDIO_VOICES> voices_;
    std::array<Player, AUDIO_PLAYERS> players_;

    // output: ring buffer of AUDIO_OUT_FRAMES stereo frames
    std::vector<i16> out_;
    size_t out_head_ = 0;           //< oldest frame
    size_t out_count_ = 0;
    u64 samples_ = 0;
    FmClockGen fm_clock_;           //< the virtual YM2612 clock of the FM envelopes and LFOs

    void setError(u32 code, u32 voice = 0xFF) { error_ = code | voice << 8; }
    u32 freeMask() const;
    u32 ownedMask(VoiceOwner owner) const;
    void freeVoice(u32 v);
    void startMacros(Voice& voice, u32 v, const MacroSet& set);
    void applyMacros(Voice& voice, u32 v);
    void stopVoice(Voice& voice, u32 v);
    void stepChannelMacros(TrackChannel& ch, Voice& voice, bool started, const MacroSet& set);
    void pushFrame(i16 left, i16 right);

    bool writeVoice(u32 v, u32 reg, u32 value, const Memory& mem);
    void keyOn(u32 v, const Memory& mem);
    void mix(Memory& mem, i32& left, i32& right);     //< writes the echo buffer (10 3.10)
    void echo(Memory& mem, i64 in_left, i64 in_right, i64& left, i64& right);
    bool writePlayer(u32 n, u32 reg, u32 value, const Memory& mem, u32& event);
    void writeVoiceSet(Voice& voice, u32 v, u32 value);
    void playerCommand(u32 n, u32 command, const Memory& mem, u32& event);

    // track player (player.cpp)
    void playTrack(u32 n, const Memory& mem, u32& event);
    void releasePlayerVoices(u32 n);
    bool stepPlayer(u32 n, const Memory& mem);          //< true = the track ended at this sample
    bool runTick(u32 n, const Memory& mem);             //< false = the track ended
    void playRow(u32 n, const Memory& mem);
    void applyChannel(TrackChannel& ch, const TrackState& song);    //< the channel's tick to its voice
};

/// Byte at `offset` of Audio RAM; 0 at or past its end (10 3.1)
u8 audioRead8(const Memory& mem, u32 offset);

/// Little-endian word at `offset` of Audio RAM; bytes past its end read 0
u32 audioRead32(const Memory& mem, u32 offset);

} // namespace vc
