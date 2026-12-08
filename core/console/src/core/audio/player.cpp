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
 *
 * The replay is a port of ProTracker 2.3D's (pt2-clone, pt2_replayer.c): replayRow is playVoice +
 * setPeriod + checkMoreEffects, replayTick is checkEffects, runTick is tickReplayer. The comments
 * name the ProTracker routine each part comes from.
 */

// standard library headers
#include <algorithm>
#include <array>

// program-specific headers
#include "core/audio/audio.h"
#include "core/audio/player.h"
#include "core/memory/memory.h"


namespace vc {

namespace {

constexpr u32 FX_ARPEGGIO = 0x0;
constexpr u32 FX_PORTA_UP = 0x1;
constexpr u32 FX_PORTA_DOWN = 0x2;
constexpr u32 FX_TONE_PORTA = 0x3;
constexpr u32 FX_VIBRATO = 0x4;
constexpr u32 FX_TONE_PORTA_VOLUME = 0x5;
constexpr u32 FX_VIBRATO_VOLUME = 0x6;
constexpr u32 FX_TREMOLO = 0x7;
constexpr u32 FX_SET_PAN = 0x8;
constexpr u32 FX_SAMPLE_OFFSET = 0x9;
constexpr u32 FX_VOLUME_SLIDE = 0xA;
constexpr u32 FX_POSITION_JUMP = 0xB;
constexpr u32 FX_SET_VOLUME = 0xC;
constexpr u32 FX_PATTERN_BREAK = 0xD;
constexpr u32 FX_EXTENDED = 0xE;
constexpr u32 FX_SET_SPEED = 0xF;
constexpr u32 FX_MARKER = 0x1F;

// FM extensions, on FM channels only (10 3.9)
constexpr u32 FX_FM_TL1 = 0x10;
constexpr u32 FX_FM_TL4 = 0x13;
constexpr u32 FX_FM_FEEDBACK = 0x14;
constexpr u32 FX_FM_ALGORITHM = 0x15;
constexpr u32 FX_FM_LFO_SPEED = 0x16;
constexpr u32 FX_FM_PMS = 0x17;
constexpr u32 FX_FM_AMS = 0x18;
constexpr u32 FM_TL_MAX = 127;
constexpr std::array<u32, 5> FM_FIELD_MAX = { 7, 12, 7, 7, 3 };     // 0x14-0x18

// Exy
constexpr u32 EX_FINE_PORTA_UP = 0x1;
constexpr u32 EX_FINE_PORTA_DOWN = 0x2;
constexpr u32 EX_GLISSANDO = 0x3;
constexpr u32 EX_VIBRATO_WAVE = 0x4;
constexpr u32 EX_FINETUNE = 0x5;
constexpr u32 EX_LOOP = 0x6;
constexpr u32 EX_TREMOLO_WAVE = 0x7;
constexpr u32 EX_RETRIGGER = 0x9;
constexpr u32 EX_FINE_VOLUME_UP = 0xA;
constexpr u32 EX_FINE_VOLUME_DOWN = 0xB;
constexpr u32 EX_NOTE_CUT = 0xC;
constexpr u32 EX_NOTE_DELAY = 0xD;
constexpr u32 EX_PATTERN_DELAY = 0xE;

constexpr u32 SPEED_MAX = 31;
constexpr i32 VOLUME_MAX = 64;
constexpr u32 NOTE_LAST = 95;
constexpr u32 SAMPLE_OFFSET_UNIT = 256;             //< 9xx: xx x 256 frames

// pitch range, period-like: Amiga periods in mode 1, minus 1/128 semitones in mode 0
constexpr i32 PERIOD_LOW = 28;
constexpr i32 PERIOD_HIGH = 6848;
constexpr i32 SEMI_LOW = -(96 * 128 - 1);
constexpr i32 SEMI_HIGH = 8 * 16;

// ProTracker vibrato / tremolo sine (pt2_tables.c vibratoTable)
constexpr u8 VIBRATO_TABLE[32] = {
    0x00, 0x18, 0x31, 0x4A, 0x61, 0x78, 0x8D, 0xA1, 0xB4, 0xC5, 0xD4, 0xE0, 0xEB, 0xF4, 0xFA, 0xFD,
    0xFF, 0xFD, 0xFA, 0xF4, 0xEB, 0xE0, 0xD4, 0xC5, 0xB4, 0xA1, 0x8D, 0x78, 0x61, 0x4A, 0x31, 0x18,
};

bool semitones(const TrackState& song) { return song.info.pitch_mode == PITCH_MODE_SEMITONES; }

/// ProTracker period amounts (slides, vibrato) count x 8 in mode 0: 1/16 semitone (10 3.9)
i32 scale(const TrackState& song) { return semitones(song) ? 8 : 1; }

i32 clampPitch(const TrackState& song, i32 pitch)
{
    return semitones(song) ? std::clamp(pitch, SEMI_LOW, SEMI_HIGH) : std::clamp(pitch, PERIOD_LOW, PERIOD_HIGH);
}

/// Period-like pitch of note 0-95 with a finetune
i32 notePitch(const TrackState& song, u32 note, i32 finetune)
{
    if (semitones(song)) {
        return -(static_cast<i32>(note) * 128 + finetune * 16);
    }
    return static_cast<i32>(notePeriod(note, finetune));
}

/// The first note at or above `pitch` (the ProTracker period table search); the last note if none
u32 noteAtOrAbove(const TrackState& song, i32 pitch, i32 finetune)
{
    for (u32 n = 0; n < NOTE_LAST; n++) {
        if (notePitch(song, n, finetune) <= pitch) {
            return n;
        }
    }
    return NOTE_LAST;
}

i32 signedNibble(u32 x) { return static_cast<i32>(x & 0xF) - ((x & 8) ? 16 : 0); }

bool hasNote(const TrackChannel& ch) { return ch.note >= 1 && ch.note <= 96; }

// effects 0x10-0x18: the channel's patch copy; a value out of range, or a sample channel, does nothing
void fmEffect(TrackChannel& ch)
{
    if (ch.sample_channel || !ch.has_patch) {
        return;
    }
    if (ch.effect <= FX_FM_TL4) {
        if (ch.param <= FM_TL_MAX) {
            ch.patch.op[ch.effect - FX_FM_TL1][FM_TL] = static_cast<u8>(ch.param);
            ch.patch_changed = true;
        }
        return;
    }
    const u32 index = ch.effect - FX_FM_FEEDBACK;
    if (ch.param > FM_FIELD_MAX[index]) {
        return;
    }
    u8* const fields[] = { &ch.patch.feedback, &ch.patch.algorithm, &ch.patch.lfo_speed, &ch.patch.pms,
                           &ch.patch.ams };
    *fields[index] = static_cast<u8>(ch.param);
    ch.patch_changed = true;
}

void volumeSlide(TrackChannel& ch)
{
    if ((ch.param & 0xF0) == 0) {
        ch.volume = std::max(ch.volume - static_cast<i32>(ch.param & 0xF), 0);
    } else {
        ch.volume = std::min(ch.volume + static_cast<i32>(ch.param >> 4), VOLUME_MAX);
    }
}

void slide(TrackChannel& ch, TrackState& song, i32 amount)
{
    ch.pitch = clampPitch(song, ch.pitch + amount * scale(song));
    ch.out_pitch = ch.pitch;
}

void trigger(TrackChannel& ch)
{
    ch.trigger = true;
    ch.trigger_start = ch.start;
    ch.trigger_past_end = ch.past_end;
}

void doRetrigger(TrackChannel& ch)
{
    trigger(ch);
    ch.out_pitch = ch.pitch;
}

// setTonePorta
void setTonePorta(TrackChannel& ch, TrackState& song)
{
    ch.wanted = notePitch(song, ch.note - 1, ch.finetune);
    ch.has_wanted = ch.pitch != ch.wanted;
    ch.porta_up = ch.pitch > ch.wanted;
}

// tonePortNoChange
void tonePortamento(TrackChannel& ch, TrackState& song)
{
    if (!ch.has_wanted) {
        return;
    }
    const i32 amount = static_cast<i32>(ch.porta_speed) * scale(song);
    if (ch.porta_up) {
        ch.pitch -= amount;
        if (ch.pitch <= ch.wanted) {
            ch.pitch = ch.wanted;
            ch.has_wanted = false;
        }
    } else {
        ch.pitch += amount;
        if (ch.pitch >= ch.wanted) {
            ch.pitch = ch.wanted;
            ch.has_wanted = false;
        }
    }
    ch.out_pitch = ch.glissando == 0 ? ch.pitch : notePitch(song, noteAtOrAbove(song, ch.pitch, ch.finetune), ch.finetune);
}

// vibrato2
void vibrato(TrackChannel& ch, TrackState& song)
{
    const u32 pos = (ch.vibrato_pos >> 2) & 0x1F;
    u32 data;
    switch (ch.wave_control & 3) {
        case 0: data = VIBRATO_TABLE[pos]; break;
        case 1: data = ch.vibrato_pos < 128 ? pos << 3 : 255 - (pos << 3); break;
        default: data = 255; break;
    }
    const i32 delta = static_cast<i32>((data * (ch.vibrato_cmd & 0xF)) >> 7) * scale(song);
    ch.out_pitch = ch.vibrato_pos < 128 ? ch.pitch + delta : ch.pitch - delta;
    ch.vibrato_pos = static_cast<u8>(ch.vibrato_pos + ((ch.vibrato_cmd >> 2) & 0x3C));
}

void tremolo(TrackChannel& ch)
{
    if (ch.param & 0x0F) {
        ch.tremolo_cmd = (ch.tremolo_cmd & 0xF0) | (ch.param & 0x0F);
    }
    if (ch.param & 0xF0) {
        ch.tremolo_cmd = (ch.param & 0xF0) | (ch.tremolo_cmd & 0x0F);
    }
    const u32 pos = (ch.tremolo_pos >> 2) & 0x1F;
    u32 data;
    switch ((ch.wave_control >> 4) & 3) {
        case 0: data = VIBRATO_TABLE[pos]; break;
        // ProTracker tests the vibrato position here (kept: the reference replay, 10 3.9)
        case 1: data = ch.vibrato_pos < 128 ? pos << 3 : 255 - (pos << 3); break;
        default: data = 255; break;
    }
    const i32 delta = static_cast<i32>((data * (ch.tremolo_cmd & 0xF)) >> 6);
    ch.out_volume = ch.tremolo_pos < 128 ? std::min(ch.volume + delta, VOLUME_MAX) : std::max(ch.volume - delta, 0);
    ch.tremolo_pos = static_cast<u8>(ch.tremolo_pos + ((ch.tremolo_cmd >> 2) & 0x3C));
}

void arpeggio(TrackChannel& ch, TrackState& song)
{
    const u32 arp_tick = song.tick % 3;
    if (arp_tick == 0) {
        ch.out_pitch = ch.pitch;
        return;
    }
    const u32 add = arp_tick == 1 ? ch.param >> 4 : ch.param & 0xF;
    const u32 base = noteAtOrAbove(song, ch.pitch, ch.finetune);
    ch.out_pitch = notePitch(song, std::min(base + add, NOTE_LAST), ch.finetune);
}

// E_Commands (ticks 0 and up)
void extended(TrackChannel& ch, TrackState& song)
{
    const u32 x = ch.param & 0xF;
    switch (ch.param >> 4) {
        case EX_FINE_PORTA_UP:
            if (song.tick == 0) {
                slide(ch, song, -static_cast<i32>(x));
            }
            break;
        case EX_FINE_PORTA_DOWN:
            if (song.tick == 0) {
                slide(ch, song, static_cast<i32>(x));
            }
            break;
        case EX_GLISSANDO:      ch.glissando = x; break;
        case EX_VIBRATO_WAVE:   ch.wave_control = (ch.wave_control & 0xF0) | x; break;
        case EX_FINETUNE:       ch.finetune = signedNibble(x); break;
        case EX_LOOP:
            if (song.tick != 0) {
                break;
            }
            if (x == 0) {
                ch.loop_row = song.row;
            } else {
                if (ch.loop_count == 0) {
                    ch.loop_count = x;
                } else if (--ch.loop_count == 0) {
                    break;
                }
                song.break_row = ch.loop_row;
                song.loop_break = true;
            }
            break;
        case EX_TREMOLO_WAVE:   ch.wave_control = (x << 4) | (ch.wave_control & 0xF); break;
        case EX_RETRIGGER:
            // tick 0 retriggers only on a row with no note; a note-off or cut cell counts as a note, so
            // its release or cut is not undone at once (10 3.9, review of step 8)
            if (x > 0 && !(song.tick == 0 && ch.note != 0) && song.tick % x == 0) {
                doRetrigger(ch);
            }
            break;
        case EX_FINE_VOLUME_UP:
            if (song.tick == 0) {
                ch.volume = std::min(ch.volume + static_cast<i32>(x), VOLUME_MAX);
            }
            break;
        case EX_FINE_VOLUME_DOWN:
            if (song.tick == 0) {
                ch.volume = std::max(ch.volume - static_cast<i32>(x), 0);
            }
            break;
        case EX_NOTE_CUT:
            if (song.tick == x) {
                ch.volume = 0;
            }
            break;
        case EX_NOTE_DELAY:
            if (song.tick == x && hasNote(ch)) {
                doRetrigger(ch);
            }
            break;
        case EX_PATTERN_DELAY:
            if (song.tick == 0 && song.pattern_delay_left == 0) {
                song.pattern_delay = x + 1;
            }
            break;
        default:
            break;                  // E0x (filter), E8x (packed as the marker), EFx (invert loop): nothing
    }
}

// checkMoreEffects: tick 0
void moreEffects(TrackChannel& ch, TrackState& song)
{
    switch (ch.effect) {
        case FX_SAMPLE_OFFSET: {
            if (ch.param > 0) {
                ch.sample_offset = ch.param;
            }
            // ProTracker moves n_start and keeps it until an instrument is set (the offset can add up)
            const u32 offset = ch.sample_offset * SAMPLE_OFFSET_UNIT;
            if (offset < ch.remaining) {
                ch.remaining -= offset;
                ch.start += offset;
            } else {
                ch.past_end = true;
            }
            return;
        }
        case FX_POSITION_JUMP:
            song.jump_target = ch.param;
            song.has_jump_target = true;
            song.break_row = 0;
            song.position_jump = true;
            return;
        case FX_PATTERN_BREAK:
            // the row number is binary in N32T (n32pack converts ProTracker's decimal)
            song.break_row = ch.param;
            song.position_jump = true;
            return;
        case FX_EXTENDED:
            extended(ch, song);
            return;
        case FX_SET_SPEED:
            if (ch.param == 0) {
                song.stop = true;                           // F00 (ProTracker 2.3D)
            } else if (ch.param <= SPEED_MAX) {
                song.new_speed = ch.param;
            } else {
                song.pending_bpm = ch.param;                // from the next tick (CIA timer)
            }
            return;
        case FX_SET_VOLUME:
            ch.volume = std::min(static_cast<i32>(ch.param), VOLUME_MAX);
            return;
        case FX_SET_PAN:
            ch.pan_set = true;
            ch.pan = ch.param == 255 ? 256 : ch.param;
            break;
        case FX_MARKER:
            song.has_marker = true;
            song.marker = ch.param;
            break;
        case FX_FM_TL1:
        case FX_FM_TL1 + 1:
        case FX_FM_TL1 + 2:
        case FX_FM_TL4:
        case FX_FM_FEEDBACK:
        case FX_FM_ALGORITHM:
        case FX_FM_LFO_SPEED:
        case FX_FM_PMS:
        case FX_FM_AMS:
            fmEffect(ch);
            break;
        default:
            break;
    }
    ch.out_pitch = ch.pitch;
}

// setPeriod
void setPeriod(TrackChannel& ch, TrackState& song)
{
    ch.pitch = notePitch(song, ch.note - 1, ch.finetune);
    if (!(ch.effect == FX_EXTENDED && (ch.param >> 4) == EX_NOTE_DELAY)) {
        if ((ch.wave_control & 0x04) == 0) {
            ch.vibrato_pos = 0;
        }
        if ((ch.wave_control & 0x40) == 0) {
            ch.tremolo_pos = 0;
        }
        // the voice takes n_start here; the 9xx run again below moves it for later notes (ProTracker)
        trigger(ch);
        ch.out_pitch = ch.pitch;
    }
    moreEffects(ch, song);
}

} // namespace


//----- the replay of one channel

void replayRow(TrackChannel& ch, TrackState& song, const TrackCell& cell)
{
    // playVoice; the instrument was loaded by the caller
    if (ch.note == 0 && ch.effect == 0 && ch.param == 0) {
        ch.out_pitch = ch.pitch;
    }
    ch.note = cell.note;
    ch.effect = cell.effect;
    ch.param = cell.param;
    if (cell.volume <= static_cast<u32>(VOLUME_MAX)) {
        ch.volume = static_cast<i32>(cell.volume);
    }

    if (hasNote(ch)) {
        if (ch.effect == FX_EXTENDED && (ch.param >> 4) == EX_FINETUNE) {
            ch.finetune = signedNibble(ch.param);
            setPeriod(ch, song);
        } else if (ch.effect == FX_TONE_PORTA || ch.effect == FX_TONE_PORTA_VOLUME) {
            setTonePorta(ch, song);
            moreEffects(ch, song);
        } else if (ch.effect == FX_SAMPLE_OFFSET) {
            moreEffects(ch, song);
            setPeriod(ch, song);
        } else {
            setPeriod(ch, song);
        }
    } else {
        // note off: FM release, a sample cut unless its volume macro has a release point; cut (10 3.9)
        if (ch.note == CELL_NOTE_OFF) {
            ch.key_off = true;
        } else if (ch.note == CELL_NOTE_CUT) {
            ch.cut = true;
        }
        moreEffects(ch, song);
    }
    ch.out_volume = ch.volume;
}

void replayTick(TrackChannel& ch, TrackState& song)
{
    // checkEffects / chkefx2
    if (ch.effect != 0 || ch.param != 0) {
        switch (ch.effect) {
            case FX_ARPEGGIO:   arpeggio(ch, song); break;
            case FX_PORTA_UP:   slide(ch, song, -static_cast<i32>(ch.param)); break;
            case FX_PORTA_DOWN: slide(ch, song, static_cast<i32>(ch.param)); break;
            case FX_TONE_PORTA:
                if (ch.param > 0) {
                    ch.porta_speed = ch.param;
                    ch.param = 0;
                }
                tonePortamento(ch, song);
                break;
            case FX_VIBRATO:
                if (ch.param & 0x0F) {
                    ch.vibrato_cmd = (ch.vibrato_cmd & 0xF0) | (ch.param & 0x0F);
                }
                if (ch.param & 0xF0) {
                    ch.vibrato_cmd = (ch.param & 0xF0) | (ch.vibrato_cmd & 0x0F);
                }
                vibrato(ch, song);
                break;
            case FX_TONE_PORTA_VOLUME:
                tonePortamento(ch, song);
                volumeSlide(ch);
                break;
            case FX_VIBRATO_VOLUME:
                vibrato(ch, song);
                volumeSlide(ch);
                break;
            case FX_EXTENDED:   extended(ch, song); break;
            default:
                ch.out_pitch = ch.pitch;
                if (ch.effect == FX_TREMOLO) {
                    tremolo(ch);
                } else if (ch.effect == FX_VOLUME_SLIDE) {
                    volumeSlide(ch);
                }
                break;
        }
    }
    // tremolo sets the voice volume itself
    if (ch.effect != FX_TREMOLO) {
        ch.out_volume = ch.volume;
    }
}

i32 fmPitch(const TrackInfo& info, i32 pitch)
{
    // mode 1: the period's frequency on the note scale; mode 0: the pitch itself (10 3.9)
    if (info.pitch_mode == PITCH_MODE_AMIGA) {
        return periodPitch128(static_cast<u32>(std::clamp(pitch, PERIOD_LOW, PERIOD_HIGH)));
    }
    return -std::clamp(pitch, SEMI_LOW, SEMI_HIGH);
}

u64 replayStep(const TrackInfo& info, const SampleHeader& header, i32 pitch, i32 macro128)
{
    // pitch mode 1: 3546895 / period Hz whatever the sample rate; mode 0: note table (10 3.9)
    if (info.pitch_mode == PITCH_MODE_AMIGA) {
        return scaleStep(periodStep(static_cast<u32>(std::clamp(pitch, PERIOD_LOW, PERIOD_HIGH))), macro128);
    }
    const i32 cents = -std::clamp(pitch, SEMI_LOW, SEMI_HIGH) - static_cast<i32>(header.base_note) * 128;
    return samplePitchStep(header.rate, cents + macro128);
}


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
    song.next_position = player.order;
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
        TrackChannel& ch = song.channels[channel];
        ch.voice = v;
        ch.sample_channel = channel >= info.fm_channels;
        ch.volume = static_cast<i32>(VOICE_VOLUME_RESET);
        ch.out_volume = ch.volume;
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
            player.position = song.next_position;
            player.row = 0;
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
    // tickReplayer
    Player& player = players_[n];
    TrackState& song = player.song;
    const TrackInfo& info = song.info;

    // a BPM set by Fxx counts from the tick after its row's first tick (ProTracker CIA timer)
    if (song.pending_bpm != 0) {
        player.bpm = song.pending_bpm;
        song.pending_bpm = 0;
    }

    bool row_tick;
    if (!song.started) {
        song.started = true;
        song.tick = 0;
        row_tick = true;
    } else {
        row_tick = ++song.tick >= player.speed;
        if (row_tick) {
            song.tick = 0;
        }
    }

    if (!row_tick) {
        for (u32 c = 0; c < info.channels(); c++) {
            replayTick(song.channels[c], song);
            applyChannel(song.channels[c], song);
        }
        return true;
    }

    if (song.pattern_delay_left == 0) {
        if (song.ending) {
            return false;                                   // the order list ran past its end
        }
        // read the row; a break to a row past the end of the pattern starts it at row 0 (ProTracker)
        song.position = song.next_position;
        const u32 rows = trackPatternRows(mem, info, trackOrder(mem, info, song.position));
        song.row = song.next_row < rows ? song.next_row : 0;
        song.next_row = song.row;
        player.position = song.position;
        player.row = song.row;
        playRow(n, mem);
    } else {
        for (u32 c = 0; c < info.channels(); c++) {
            replayTick(song.channels[c], song);
            applyChannel(song.channels[c], song);
        }
    }

    // the next row
    ++song.next_row;
    if (song.pattern_delay > 0) {
        song.pattern_delay_left = song.pattern_delay;
        song.pattern_delay = 0;
    }
    if (song.pattern_delay_left > 0 && --song.pattern_delay_left > 0) {
        --song.next_row;
    }
    if (song.loop_break) {
        song.next_row = song.break_row;
        song.break_row = 0;
        song.loop_break = false;
    }
    const u32 rows = trackPatternRows(mem, info, trackOrder(mem, info, song.position));
    if (song.next_row >= rows || song.position_jump) {
        // nextPosition
        song.next_row = song.break_row;
        song.break_row = 0;
        song.position_jump = false;
        song.next_position = song.has_jump_target ? song.jump_target : song.position + 1;
        song.has_jump_target = false;
        song.ending = song.next_position >= info.orders;
    }
    return !song.stop;
}

void Audio::playRow(u32 n, const Memory& mem)
{
    Player& player = players_[n];
    TrackState& song = player.song;
    const TrackInfo& info = song.info;
    const u32 pattern = trackOrder(mem, info, song.position);

    for (u32 c = 0; c < info.channels(); c++) {
        const TrackCell cell = trackCell(mem, info, pattern, song.row, c);
        TrackChannel& ch = song.channels[c];

        // an FM instrument: the channel's patch copy, volume 64 (10 3.9)
        if (!ch.sample_channel && cell.instrument != 0) {
            FmParams params;
            if (readFmPatch(mem, trackInstrument(mem, info, cell.instrument), params) == AUDIO_ERR_OK) {
                ch.patch = params;
                ch.has_patch = true;
                ch.patch_changed = true;
                ch.volume = static_cast<i32>(VOICE_VOLUME_RESET);
            }
        }
        // an instrument loads its sample, volume and finetune, without a retrigger (playVoice)
        if (ch.sample_channel && cell.instrument != 0) {
            SampleHeader header;
            if (readSampleHeader(mem, trackInstrument(mem, info, cell.instrument), header) == AUDIO_ERR_OK) {
                ch.header = header;
                ch.has_header = true;
                ch.volume = static_cast<i32>(header.volume);
                ch.finetune = header.finetune;
                ch.start = 0;
                ch.remaining = header.loop_length > 0 ? header.loop_start + header.loop_length : header.length;
                ch.past_end = false;
            }
        }
        replayRow(ch, song, cell);
        applyChannel(ch, song);
    }

    if (song.new_speed != 0) {
        player.speed = song.new_speed;
        song.new_speed = 0;
    }
    if (song.has_marker) {
        player.marker = song.marker;
        song.has_marker = false;
    }
}

void Audio::stepChannelMacros(TrackChannel& ch, Voice& voice, bool started, const MacroSet& set)
{
    // a trigger starts the macros (first value); every other tick is one step; key off: release
    if (ch.cut) {
        voice.macros.clear();
    }
    if (started) {
        voice.macros.start(set);
        return;
    }
    if (ch.key_off) {
        voice.macros.release();
    }
    voice.macros.step();
}

void Audio::applyChannel(TrackChannel& ch, const TrackState& song)
{
    Voice& voice = voices_[ch.voice];
    if (!ch.sample_channel) {
        // FM: cut, release, trigger with the channel's patch, then patch changes and the pitch (10 3.9)
        if (ch.cut) {
            voice.fm.cut();
        }
        if (ch.key_off) {
            voice.fm.keyOff();
        }
        // the macros first, then a key on at the final pitch: the attack rate includes key scaling
        const bool started = ch.trigger && ch.has_patch;
        stepChannelMacros(ch, voice, started, ch.patch.macro_set);
        const MacroOutput& out = voice.macros.output();
        if (started) {
            voice.fm.keyOn(ch.patch, fmPitch(song.info, ch.out_pitch), out.pitch128, out.tl);
            ch.patch_changed = false;
        }
        if (ch.patch_changed) {
            voice.fm.params() = ch.patch;
            voice.fm.update();
        }
        voice.fm.setPitch128(fmPitch(song.info, ch.out_pitch));
        voice.fm.setMacros(voice.macros.output().pitch128, voice.macros.output().tl);
        if (ch.pan_set) {
            voice.pan = ch.pan;
        }
        voice.volume = static_cast<u32>(ch.out_volume);
    } else {
        // note off: a volume macro with a release point runs it, else a cut (10 3.9)
        const bool releases = ch.key_off && !ch.cut && voice.macros.hasReleasingVolume();
        if (ch.cut || (ch.key_off && !releases)) {
            voice.sample.cut();
            voice.macros.clear();
        }
        if (ch.trigger && ch.has_header) {
            // a 9xx past the end: the loop only, or nothing without a loop (10 3.9)
            if (!ch.trigger_past_end) {
                voice.sample.keyOnAt(ch.header, ch.trigger_start);
            } else if (ch.header.loop_length > 0) {
                voice.sample.keyOnAt(ch.header, ch.header.loop_start);
            } else {
                voice.sample.cut();
            }
            // a trigger that plays nothing leaves no macros of the previous note running
            if (!voice.sample.sounding()) {
                voice.macros.clear();
            }
        }
        stepChannelMacros(ch, voice, ch.trigger && ch.has_header && voice.sample.sounding(), ch.header.macro_set);
        if (ch.has_header) {
            // the macro pitch on top of the channel's (both modes, 10 3.9)
            voice.sample.setStep(replayStep(song.info, ch.header, ch.out_pitch, voice.macros.output().pitch128));
        }
        if (ch.pan_set) {
            voice.pan = ch.pan;
        }
        voice.volume = static_cast<u32>(ch.out_volume);
    }
    if (voice.macros.releaseEnded()) {
        stopVoice(voice, ch.voice);
    }
    ch.trigger = false;
    ch.cut = false;
    ch.key_off = false;
    ch.patch_changed = false;
    ch.pan_set = false;
}

} // namespace vc
