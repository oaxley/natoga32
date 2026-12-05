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
 * @brief	Virtual Console - Audio chip: track player (10 3.5, 3.9)
 */

// program-specific headers
#include "core/audio/audio.h"
#include "core/audio/player.h"
#include "core/memory.h"


namespace vc {

namespace {

// effects handled on the row (tick 0); the rest come in 10 step 6b
constexpr u32 FX_POSITION_JUMP = 0x0B;
constexpr u32 FX_SET_VOLUME = 0x0C;
constexpr u32 FX_PATTERN_BREAK = 0x0D;
constexpr u32 FX_SET_SPEED = 0x0F;
constexpr u32 FX_MARKER = 0x1F;

constexpr u32 SPEED_MAX = 31;
constexpr u32 CELL_VOLUME_MAX = 64;

} // namespace


//----- play, stop

void Audio::playTrack(u32 n, const Memory& mem, u32& event)
{
    Player& player = players_[n];

    // every check runs before anything changes (10 3.5, decision 33)
    TrackInfo info;
    u32 code = checkTrack(mem, player.track, info);
    if (code == AUDIO_ERR_OK && player.order >= info.orders) {
        code = AUDIO_ERR_VALUE;
    }
    // the voices this player owns count as free (a restart reuses them)
    const u32 available = freeMask() | player.voices;
    const u32 fm_free = static_cast<u32>(__builtin_popcount(available & AUDIO_FM_MASK));
    const u32 sample_free = static_cast<u32>(__builtin_popcount(available & ~AUDIO_FM_MASK & AUDIO_VOICE_MASK));
    if (code == AUDIO_ERR_OK && (info.fm_channels > fm_free || info.sample_channels > sample_free)) {
        code = AUDIO_ERR_VOICES;
    }
    if (code != AUDIO_ERR_OK) {
        player.error = code;
        event = HW_AUDIO0 + n;
        return;
    }

    releasePlayerVoices(n);

    // the F lowest free FM voices, then the S lowest free sample voices: channel c = c-th voice
    TrackState& song = player.song;
    song = TrackState{};
    song.info = info;
    u32 channel = 0;
    for (u32 v = 0; v < AUDIO_VOICES && channel < info.channels(); v++) {
        const bool wanted = channel < info.fm_channels ? isFmVoice(v) : !isFmVoice(v);
        if (!wanted || voices_[v].owner != VoiceOwner::Free) {
            continue;
        }
        voices_[v].owner = VoiceOwner::Player;
        voices_[v].player = n;
        voices_[v].pan = trackPan(mem, info, channel);
        player.voices |= 1u << v;
        song.channels[channel].voice = v;
        song.channels[channel].volume = VOICE_VOLUME_RESET;
        ++channel;
    }

    player.error = AUDIO_ERR_OK;
    player.marker = 0;
    player.speed = info.speed;
    player.bpm = info.bpm;
    player.position = player.order;
    player.row = 0;
    player.state = PlayerState::Playing;
}

void Audio::releasePlayerVoices(u32 n)
{
    Player& player = players_[n];
    for (u32 v = 0; v < AUDIO_VOICES; v++) {
        if (player.voices & (1u << v)) {
            freeVoice(v);
        }
    }
    player.voices = 0;
}


//----- ticks

bool Audio::stepPlayer(u32 n, const Memory& mem)
{
    Player& player = players_[n];
    TrackState& song = player.song;

    // a tick starts when the previous one is over; it runs before the sample is mixed (10 3.5)
    if (song.samples_left == 0) {
        if (!runTick(n, mem)) {
            releasePlayerVoices(n);
            player.state = PlayerState::Stopped;
            return true;
        }
        // 120000 / BPM samples, the remainder carried to the next ticks (decision 25)
        const u32 total = song.remainder + TICK_SAMPLES_PER_BPM;
        song.samples_left = total / player.bpm;
        song.remainder = total % player.bpm;
    }
    --song.samples_left;
    return false;
}

bool Audio::runTick(u32 n, const Memory& mem)
{
    Player& player = players_[n];
    TrackState& song = player.song;

    if (!song.started) {
        song.started = true;
        song.tick = 0;
        return playRow(n, mem);
    }
    if (++song.tick < player.speed) {
        return true;                                        // tick effects: step 6b
    }
    song.tick = 0;

    // next row: a jump of the row just played, else the row below (end of pattern: next position)
    if (song.jump) {
        song.jump = false;
        player.position = song.jump_position;
        player.row = song.jump_row;
    } else if (++player.row >= trackPatternRows(mem, song.info, trackOrder(mem, song.info, player.position))) {
        player.row = 0;
        ++player.position;
    }
    if (player.position >= song.info.orders) {
        return false;                                       // the order list ran past its end
    }
    // a break to a row past the end of the pattern starts it at row 0 (ProTracker)
    if (player.row >= trackPatternRows(mem, song.info, trackOrder(mem, song.info, player.position))) {
        player.row = 0;
    }
    return playRow(n, mem);
}

bool Audio::playRow(u32 n, const Memory& mem)
{
    Player& player = players_[n];
    TrackState& song = player.song;
    const TrackInfo& info = song.info;
    const u32 pattern = trackOrder(mem, info, player.position);

    bool go_on = true;
    for (u32 c = 0; c < info.channels(); c++) {
        const TrackCell cell = trackCell(mem, info, pattern, player.row, c);
        TrackChannel& ch = song.channels[c];
        Voice& voice = voices_[ch.voice];
        const bool sample_channel = c >= info.fm_channels;

        // FM channels play from 10 step 8; their flow effects act already
        if (sample_channel) {
            if (cell.instrument != 0) {
                SampleHeader header;
                if (readSampleHeader(mem, trackInstrument(mem, info, cell.instrument), header) == AUDIO_ERR_OK) {
                    ch.instrument = cell.instrument;
                    ch.header = header;
                    ch.has_header = true;
                    ch.volume = header.volume;
                    ch.finetune = header.finetune;
                }
            }
            if (cell.note >= 1 && cell.note <= 96 && ch.has_header) {
                ch.note = cell.note - 1;
                startNote(ch, info, voice);
            } else if (cell.note == CELL_NOTE_OFF || cell.note == CELL_NOTE_CUT) {
                // a sample with no volume macro: key off = cut (macros: step 8)
                voice.sample.cut();
            }
            if (cell.volume <= CELL_VOLUME_MAX) {
                ch.volume = cell.volume;
            }
        }

        switch (cell.effect) {
            case FX_POSITION_JUMP:
                // row 0 of position xx; a later Dxx on the row sets the row (ProTracker)
                song.jump = true;
                song.jump_position = cell.param;
                song.jump_row = 0;
                break;
            case FX_PATTERN_BREAK:
                // the row number is binary in N32T (n32pack converts ProTracker's decimal)
                if (!song.jump) {
                    song.jump_position = player.position + 1;
                }
                song.jump = true;
                song.jump_row = cell.param;
                break;
            case FX_SET_VOLUME:
                if (sample_channel) {
                    ch.volume = cell.param > CELL_VOLUME_MAX ? CELL_VOLUME_MAX : cell.param;
                }
                break;
            case FX_SET_SPEED:
                // F00 stops the track (ProTracker 2.3D); 1-31 speed, 32-255 BPM
                if (cell.param == 0) {
                    go_on = false;
                } else if (cell.param <= SPEED_MAX) {
                    player.speed = cell.param;
                } else {
                    player.bpm = cell.param;
                }
                break;
            case FX_MARKER:
                player.marker = cell.param;
                break;
            default:
                break;                                      // other effects: step 6b; unknown: nothing
        }
        voice.volume = ch.volume;
    }
    return go_on;
}

void Audio::startNote(TrackChannel& ch, const TrackInfo& info, Voice& voice)
{
    // pitch mode 1: ProTracker period, 3546895 / p Hz whatever the sample rate; mode 0: note table (10 3.9)
    u64 step;
    if (info.pitch_mode == PITCH_MODE_AMIGA) {
        ch.period = notePeriod(ch.note, ch.finetune);
        step = periodStep(ch.period);
    } else {
        ch.cents = (static_cast<i32>(ch.note) - static_cast<i32>(ch.header.base_note)) * 128 + ch.finetune * 16;
        step = samplePitchStep(ch.header.rate, ch.cents);
    }
    voice.sample.keyOn(ch.header, 0);
    voice.sample.setStep(step);
}

} // namespace vc
