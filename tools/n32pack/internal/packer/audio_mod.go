// .MOD to N32T track conversion for the NATOGA32 cartridge packer (10 3.9)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"encoding/binary"
	"errors"
	"fmt"
	"strings"
)

// N32T / N32S layout (10 3.8, 3.9)
const (
	trackHeaderSize  = 0x20
	trackCellSize    = 5
	trackPatternSize = 8
	sampleHeaderSize = 0x20
	audioRAMSize     = 1 << 20

	cellVolumeNone = 255
	fxPatternBreak = 0x0D
	fxExtended     = 0x0E
	fxMarker       = 0x1F

	modRows         = 64
	modSamples      = 31
	modSampleInfo   = 20   // first sample header
	modSampleSize   = 30   // bytes per sample header
	modSongLength   = 950  // order count
	modOrderTable   = 952  // 128 pattern numbers
	modSignature    = 1080 // 4 bytes
	modPatterns     = 1084 // first pattern
	modOrderMax     = 128
	modSampleRate   = 8363 // Hz at note 48, used only outside pitch mode 1
	modBaseNote     = 48
	modSpeed        = 6
	modBPM          = 125
	modFirstNote    = 37 // cell note of ProTracker C-1 (note 36)
	modPanSoftLeft  = 64
	modPanSoftRight = 192
)

// ProTracker 2.3D periods of C-1 ... B-3 at finetune 0: a cell period maps to the first entry it is at or above
var modPeriods = [36]int{
	856, 808, 762, 720, 678, 640, 604, 570, 538, 508, 480, 453,
	428, 404, 381, 360, 339, 320, 302, 285, 269, 254, 240, 226,
	214, 202, 190, 180, 170, 160, 151, 143, 135, 127, 120, 113,
}

// modChannels gives the channel count of each accepted signature
var modChannels = map[string]int{"M.K.": 4, "M!K!": 4, "4CHN": 4, "FLT4": 4, "6CHN": 6, "8CHN": 8}

type modSample struct {
	length, loopStart, loopLength int // bytes
	finetune                      int // -8..7
	volume                        int
	data                          []byte
}

// modNote returns the N32T cell note of an Amiga period (0 = no note)
func modNote(period int) uint8 {
	if period == 0 {
		return 0
	}
	for i, p := range modPeriods {
		if period >= p {
			return uint8(modFirstNote + i)
		}
	}
	return uint8(modFirstNote + len(modPeriods) - 1)
}

// modEffect converts a MOD effect: Dxx decimal row to binary (above 63: row 0, as ProTracker),
// E8x to the marker effect (decision 31); the others are copied
func modEffect(effect, param uint8) (uint8, uint8) {
	switch {
	case effect == fxPatternBreak:
		row := (param>>4)*10 + param&0x0F
		if row > modRows-1 {
			row = 0
		}
		return effect, row
	case effect == fxExtended && param>>4 == 0x8:
		return fxMarker, param & 0x0F
	}
	return effect, param
}

// convertMod turns a 31-instrument .MOD file into an N32T track: pitch mode 1, 4, 6 or 8 sample channels,
// 8-bit N32S samples. pan is "soft" (64 / 192, the default) or "amiga" (0 / 256)
func convertMod(mod []byte, pan string) ([]byte, error) {
	if len(mod) < modPatterns {
		return nil, errors.New("not a 31-instrument MOD file: too short")
	}
	signature := string(mod[modSignature : modSignature+4])
	channels, ok := modChannels[signature]
	if !ok {
		return nil, fmt.Errorf("MOD signature %q not supported: M.K., M!K!, 4CHN, FLT4, 6CHN or 8CHN", signature)
	}
	orders := int(mod[modSongLength])
	if orders < 1 || orders > modOrderMax {
		return nil, fmt.Errorf("MOD song length %d: must be 1 to 128", orders)
	}
	// the file holds every pattern of the 128-entry table; the track only those of the song
	filePatterns, patterns := 0, 0
	for i := 0; i < modOrderMax; i++ {
		p := int(mod[modOrderTable+i])
		if p >= modOrderMax {
			return nil, fmt.Errorf("MOD order %d: pattern %d past 127", i, p)
		}
		filePatterns = max(filePatterns, p+1)
		if i < orders {
			patterns = max(patterns, p+1)
		}
	}
	patternBytes := modRows * channels * 4
	sampleData := modPatterns + filePatterns*patternBytes
	if len(mod) < sampleData {
		return nil, fmt.Errorf("MOD file truncated: %d patterns need %d bytes, the file has %d", filePatterns, sampleData, len(mod))
	}

	// samples; data past the end of the file reads as silence (truncated files are common)
	samples := make([]modSample, modSamples)
	at := sampleData
	for i := range samples {
		h := mod[modSampleInfo+i*modSampleSize:]
		s := &samples[i]
		s.length = int(binary.BigEndian.Uint16(h[22:])) * 2
		s.finetune = int(int8(h[24]<<4) >> 4)
		s.volume = min(int(h[25]), 64)
		s.loopStart = int(binary.BigEndian.Uint16(h[26:])) * 2
		s.loopLength = int(binary.BigEndian.Uint16(h[28:])) * 2
		// loop length of 2 words or less: no loop (10 3.9); a loop past the end is cut to the end
		if s.loopLength <= 4 || s.loopStart >= s.length {
			s.loopStart, s.loopLength = 0, 0
		} else if s.loopStart+s.loopLength > s.length {
			s.loopLength = s.length - s.loopStart
		}
		s.data = make([]byte, s.length)
		if at < len(mod) {
			copy(s.data, mod[at:])
		}
		at += s.length
	}

	// layout: header, pans, orders, pattern table, instrument table, patterns, samples
	out := make([]byte, trackHeaderSize)
	grow := func(n int) int {
		start := len(out)
		out = append(out, make([]byte, n)...)
		return start
	}
	align := func() {
		for len(out)%4 != 0 {
			out = append(out, 0)
		}
	}

	panAt := grow(channels)
	left, right := byte(modPanSoftLeft), byte(modPanSoftRight)
	if pan == "amiga" {
		left, right = 0, 255 // 255 = 256
	}
	for c := 0; c < channels; c++ {
		// Amiga order: left, right, right, left
		if c%4 == 0 || c%4 == 3 {
			out[panAt+c] = left
		} else {
			out[panAt+c] = right
		}
	}
	align()
	orderAt := grow(orders)
	copy(out[orderAt:], mod[modOrderTable:modOrderTable+orders])
	align()
	patternTable := grow(patterns * trackPatternSize)
	instrumentTable := grow(modSamples * 4)

	for p := 0; p < patterns; p++ {
		data := grow(modRows * channels * trackCellSize)
		binary.LittleEndian.PutUint32(out[patternTable+p*trackPatternSize:], uint32(data))
		binary.LittleEndian.PutUint16(out[patternTable+p*trackPatternSize+4:], modRows)
		src := mod[modPatterns+p*patternBytes:]
		for i := 0; i < modRows*channels; i++ {
			c := src[i*4 : i*4+4]
			period := int(c[0]&0x0F)<<8 | int(c[1])
			instrument := c[0]&0xF0 | c[2]>>4
			effect, param := modEffect(c[2]&0x0F, c[3])
			cell := out[data+i*trackCellSize:]
			cell[0] = modNote(period)
			cell[1] = instrument
			cell[2] = cellVolumeNone
			cell[3] = effect
			cell[4] = param
			if instrument > modSamples {
				return nil, fmt.Errorf("MOD pattern %d: instrument %d past 31", p, instrument)
			}
		}
	}
	align()

	for i, s := range samples {
		header := grow(sampleHeaderSize + s.length)
		binary.LittleEndian.PutUint32(out[instrumentTable+4*i:], uint32(header))
		writeSampleHeader(out[header:], sampleHeader{
			format: 0, volume: uint8(s.volume), baseNote: modBaseNote, rate: modSampleRate,
			length: uint32(s.length), loopStart: uint32(s.loopStart), loopLength: uint32(s.loopLength),
			finetune: int8(s.finetune),
		})
		copy(out[header+sampleHeaderSize:], s.data)
		align()
	}

	if len(out) > audioRAMSize {
		return nil, fmt.Errorf("the converted track is %d bytes, over the 1 MiB of Audio RAM", len(out))
	}
	copy(out[0:], "N32T")
	out[4] = 1
	out[5] = 1 // pitch mode 1: Amiga periods
	out[6] = 0
	out[7] = uint8(channels)
	out[8] = modSpeed
	out[9] = modBPM
	binary.LittleEndian.PutUint16(out[0x0A:], uint16(orders))
	binary.LittleEndian.PutUint16(out[0x0C:], uint16(patterns))
	binary.LittleEndian.PutUint16(out[0x0E:], modSamples)
	binary.LittleEndian.PutUint32(out[0x10:], uint32(orderAt))
	binary.LittleEndian.PutUint32(out[0x14:], uint32(patternTable))
	binary.LittleEndian.PutUint32(out[0x18:], uint32(instrumentTable))
	binary.LittleEndian.PutUint32(out[0x1C:], uint32(len(out)))
	return out, nil
}

// sampleHeader holds the fields of an N32S header (10 3.8)
type sampleHeader struct {
	format, volume, baseNote uint8
	rate, length             uint32
	loopStart, loopLength    uint32
	finetune                 int8
}

// writeSampleHeader writes the 32-byte N32S header at the start of b
func writeSampleHeader(b []byte, h sampleHeader) {
	copy(b[0:], "N32S")
	b[4] = 1
	b[5] = h.format
	b[6] = h.volume
	b[7] = h.baseNote
	binary.LittleEndian.PutUint32(b[0x08:], h.rate)
	binary.LittleEndian.PutUint32(b[0x0C:], h.length)
	binary.LittleEndian.PutUint32(b[0x10:], h.loopStart)
	binary.LittleEndian.PutUint32(b[0x14:], h.loopLength)
	b[0x18] = 0
	b[0x19] = uint8(h.finetune)
	for i := 0x1A; i < sampleHeaderSize; i++ {
		b[i] = 0
	}
}

// isModFile reports whether the file name ends in .mod (any case)
func isModFile(name string) bool { return hasExt(name, ".mod") }

// isWavFile reports whether the file name ends in .wav (any case)
func isWavFile(name string) bool { return hasExt(name, ".wav") }

func hasExt(name, ext string) bool {
	return len(name) >= len(ext) && strings.EqualFold(name[len(name)-len(ext):], ext)
}

// convertAudio converts the payload of an audio asset (10 decision 9): an ATRK from a .mod file becomes N32T,
// an APCM from a .wav file becomes N32S; an AIFM must be an N32F patch; any other file is copied as it is
func convertAudio(a Asset, payload []byte) ([]byte, error) {
	switch {
	case a.Type == "AIFM":
		return payload, checkFmPatch(payload)
	case a.Type == "ATRK" && isModFile(a.File):
		return convertMod(payload, a.Pan)
	case a.Type == "APCM" && isWavFile(a.File):
		return convertWav(payload)
	}
	return payload, nil
}
