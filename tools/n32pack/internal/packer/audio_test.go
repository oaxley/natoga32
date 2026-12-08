// Tests of the .MOD and .WAV conversions
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"bytes"
	"encoding/binary"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

var updateGolden = flag.Bool("update", false, "rewrite the golden files")

// modCell is one MOD cell
type modCell struct {
	period     int
	instrument int
	effect     uint8
	param      uint8
}

// modSampleDef is one MOD sample header and its data
type modSampleDef struct {
	words, loopStart, loopWords int
	finetune, volume            int
	data                        []byte
}

// modFile is a MOD file to build
type modFile struct {
	signature string
	channels  int
	orders    []int
	patterns  [][][]modCell // [pattern][row][channel], rows <= 64
	samples   map[int]modSampleDef
	truncate  int // bytes cut off the end
}

func (f modFile) bytes() []byte {
	out := make([]byte, modPatterns)
	copy(out, "test song")
	for i, s := range f.samples {
		h := out[modSampleInfo+(i-1)*modSampleSize:]
		binary.BigEndian.PutUint16(h[22:], uint16(s.words))
		h[24] = uint8(s.finetune) & 0x0F
		h[25] = uint8(s.volume)
		binary.BigEndian.PutUint16(h[26:], uint16(s.loopStart/2))
		binary.BigEndian.PutUint16(h[28:], uint16(s.loopWords))
	}
	out[modSongLength] = uint8(len(f.orders))
	out[modSongLength+1] = 127
	for i, p := range f.orders {
		out[modOrderTable+i] = uint8(p)
	}
	copy(out[modSignature:], f.signature)
	for _, rows := range f.patterns {
		pattern := make([]byte, modRows*f.channels*4)
		for r, row := range rows {
			for c, cell := range row {
				b := pattern[(r*f.channels+c)*4:]
				b[0] = uint8(cell.instrument&0xF0) | uint8(cell.period>>8)
				b[1] = uint8(cell.period)
				b[2] = uint8(cell.instrument&0x0F)<<4 | cell.effect
				b[3] = cell.param
			}
		}
		out = append(out, pattern...)
	}
	for i := 1; i <= modSamples; i++ {
		if s, ok := f.samples[i]; ok {
			data := make([]byte, s.words*2)
			copy(data, s.data)
			out = append(out, data...)
		}
	}
	return out[:len(out)-f.truncate]
}

func newMod(signature string, channels int) modFile {
	f := modFile{signature: signature, channels: channels, orders: []int{0}, samples: map[int]modSampleDef{}}
	f.patterns = [][][]modCell{make([][]modCell, modRows)}
	for r := range f.patterns[0] {
		f.patterns[0][r] = make([]modCell, channels)
	}
	return f
}

// track field readers
func u16(b []byte, at int) int { return int(binary.LittleEndian.Uint16(b[at:])) }
func u32(b []byte, at int) int { return int(binary.LittleEndian.Uint32(b[at:])) }

func trackCellAt(track []byte, pattern, row, channel int) []byte {
	channels := int(track[6]) + int(track[7])
	data := u32(track, u32(track, 0x14)+pattern*trackPatternSize)
	return track[data+(row*channels+channel)*trackCellSize:][:trackCellSize]
}

func trackSample(track []byte, instrument int) []byte {
	return track[u32(track, u32(track, 0x18)+4*(instrument-1)):]
}

func TestConvertModHeaderAndChannels(t *testing.T) {
	for signature, channels := range modChannels {
		f := newMod(signature, channels)
		track, err := convertMod(f.bytes(), "")
		if err != nil {
			t.Fatalf("%s: %v", signature, err)
		}
		if string(track[0:4]) != "N32T" || track[4] != 1 || track[5] != 1 || track[6] != 0 || int(track[7]) != channels {
			t.Errorf("%s: header % x", signature, track[0:8])
		}
		if track[8] != 6 || track[9] != 125 || u16(track, 0x0A) != 1 || u16(track, 0x0C) != 1 || u16(track, 0x0E) != 31 {
			t.Errorf("%s: speed, BPM, counts % x", signature, track[8:16])
		}
		if u32(track, 0x1C) != len(track) || len(track)%4 != 0 {
			t.Errorf("%s: length %d, file %d", signature, u32(track, 0x1C), len(track))
		}
		if rows := u16(track, u32(track, 0x14)+4); rows != 64 {
			t.Errorf("%s: %d rows", signature, rows)
		}
		// soft Amiga pans: left, right, right, left
		want := []byte{64, 192, 192, 64, 64, 192, 192, 64}[:channels]
		if got := track[trackHeaderSize : trackHeaderSize+channels]; !bytes.Equal(got, want) {
			t.Errorf("%s: pans %v, want %v", signature, got, want)
		}
	}
}

func TestConvertModRefused(t *testing.T) {
	bad := newMod("M.K.", 4)
	bad.signature = "XM!!"
	_, err := convertMod(bad.bytes(), "")
	if err == nil || !strings.Contains(err.Error(), `"XM!!" not supported`) {
		t.Errorf("bad signature: %v", err)
	}
	if _, err := convertMod(make([]byte, 600), ""); err == nil || !strings.Contains(err.Error(), "too short") {
		t.Errorf("15-instrument size: %v", err)
	}
	truncated := newMod("M.K.", 4)
	truncated.truncate = 100
	if _, err := convertMod(truncated.bytes(), ""); err == nil || !strings.Contains(err.Error(), "truncated") {
		t.Errorf("truncated pattern: %v", err)
	}
	empty := newMod("M.K.", 4)
	empty.orders = nil
	if _, err := convertMod(empty.bytes(), ""); err == nil || !strings.Contains(err.Error(), "song length 0") {
		t.Errorf("song length 0: %v", err)
	}
}

func TestConvertModCells(t *testing.T) {
	f := newMod("M.K.", 4)
	row := f.patterns[0]
	row[0][0] = modCell{856, 1, 0x0, 0x37}  // C-1, arpeggio
	row[1][1] = modCell{113, 31, 0xD, 0x25} // B-3, break to row 25 (decimal)
	row[2][2] = modCell{0, 0, 0xD, 0x70}    // break past row 63: row 0
	row[3][3] = modCell{0, 0, 0xE, 0x85}    // E85: marker 5
	row[4][0] = modCell{0, 0, 0xE, 0x93}    // other Exy copied
	row[5][0] = modCell{810, 0, 0x0, 0x00}  // a finetuned period: the note at or above (C#-1)
	row[6][0] = modCell{100, 0, 0x0, 0x00}  // above B-3: B-3
	track, err := convertMod(f.bytes(), "")
	if err != nil {
		t.Fatal(err)
	}
	for _, c := range []struct {
		row, channel int
		want         []byte
	}{
		{0, 0, []byte{37, 1, 255, 0x0, 0x37}},
		{1, 1, []byte{72, 31, 255, 0xD, 25}},
		{2, 2, []byte{0, 0, 255, 0xD, 0}},
		{3, 3, []byte{0, 0, 255, 0x1F, 5}},
		{4, 0, []byte{0, 0, 255, 0xE, 0x93}},
		{5, 0, []byte{38, 0, 255, 0, 0}},
		{6, 0, []byte{72, 0, 255, 0, 0}},
		{7, 0, []byte{0, 0, 255, 0, 0}},
	} {
		if got := trackCellAt(track, 0, c.row, c.channel); !bytes.Equal(got, c.want) {
			t.Errorf("row %d channel %d: %v, want %v", c.row, c.channel, got, c.want)
		}
	}
}

func TestConvertModOrdersAndPatterns(t *testing.T) {
	f := newMod("M.K.", 4)
	f.patterns = append(f.patterns, f.patterns[0], f.patterns[0])
	f.orders = []int{1, 0, 1}
	// order 3 (past the song length) names pattern 2: in the file, not in the track
	track, err := convertMod(append(f.bytes()[:modOrderTable+3], f.bytes()[modOrderTable+3:]...), "")
	if err != nil {
		t.Fatal(err)
	}
	b := f.bytes()
	b[modOrderTable+3] = 2
	if track, err = convertMod(b, ""); err != nil {
		t.Fatal(err)
	}
	if u16(track, 0x0A) != 3 || u16(track, 0x0C) != 2 {
		t.Errorf("orders %d, patterns %d; want 3, 2", u16(track, 0x0A), u16(track, 0x0C))
	}
	if got := track[u32(track, 0x10):][:3]; !bytes.Equal(got, []byte{1, 0, 1}) {
		t.Errorf("order list %v", got)
	}
}

func TestConvertModSamples(t *testing.T) {
	f := newMod("M.K.", 4)
	f.samples[1] = modSampleDef{words: 4, finetune: -3, volume: 40, data: []byte{1, 2, 3, 0xFF, 5, 6, 7, 8}}
	f.samples[2] = modSampleDef{words: 8, loopStart: 4, loopWords: 4, volume: 70}
	f.samples[3] = modSampleDef{words: 8, loopStart: 4, loopWords: 2, volume: 10} // 2 words: no loop
	f.samples[4] = modSampleDef{words: 8, loopStart: 8, loopWords: 8}             // past the end: cut to the end
	f.samples[5] = modSampleDef{words: 2, data: []byte{9, 9, 9, 9}}
	f.truncate = 2 // the last sample loses 2 bytes: silence
	track, err := convertMod(f.bytes(), "amiga")
	if err != nil {
		t.Fatal(err)
	}
	if got := track[trackHeaderSize : trackHeaderSize+4]; !bytes.Equal(got, []byte{0, 255, 255, 0}) {
		t.Errorf("amiga pans %v", got)
	}
	check := func(instrument int, volume, length, loopStart, loopLength int, finetune int8) []byte {
		t.Helper()
		s := trackSample(track, instrument)
		if string(s[0:4]) != "N32S" || s[4] != 1 || s[5] != 0 || s[7] != 48 || u32(s, 8) != 8363 {
			t.Errorf("instrument %d header % x", instrument, s[0:12])
		}
		if int(s[6]) != volume || u32(s, 0x0C) != length || u32(s, 0x10) != loopStart || u32(s, 0x14) != loopLength ||
			int8(s[0x19]) != finetune {
			t.Errorf("instrument %d: volume %d length %d loop %d+%d finetune %d", instrument, s[6], u32(s, 0x0C),
				u32(s, 0x10), u32(s, 0x14), int8(s[0x19]))
		}
		return s[sampleHeaderSize:]
	}
	if data := check(1, 40, 8, 0, 0, -3); !bytes.Equal(data[:8], []byte{1, 2, 3, 0xFF, 5, 6, 7, 8}) {
		t.Errorf("instrument 1 data %v", data[:8])
	}
	check(2, 64, 16, 4, 8, 0)
	check(3, 10, 16, 0, 0, 0)
	check(4, 0, 16, 8, 8, 0)
	if data := check(5, 0, 4, 0, 0, 0); !bytes.Equal(data[:4], []byte{9, 9, 0, 0}) {
		t.Errorf("truncated sample data %v", data[:4])
	}
	check(6, 0, 0, 0, 0, 0)
}

// wavFile builds a WAV file
func wavFile(format, channels, bits uint16, rate uint32, data []byte) []byte {
	out := []byte("RIFF\x00\x00\x00\x00WAVE")
	out = append(out, "LIST\x02\x00\x00\x00ab"...) // a chunk to skip
	out = append(out, "fmt \x10\x00\x00\x00"...)
	out = binary.LittleEndian.AppendUint16(out, format)
	out = binary.LittleEndian.AppendUint16(out, channels)
	out = binary.LittleEndian.AppendUint32(out, rate)
	out = binary.LittleEndian.AppendUint32(out, rate*uint32(channels*bits/8))
	out = binary.LittleEndian.AppendUint16(out, channels*bits/8)
	out = binary.LittleEndian.AppendUint16(out, bits)
	out = append(out, "data"...)
	out = binary.LittleEndian.AppendUint32(out, uint32(len(data)))
	out = append(out, data...)
	binary.LittleEndian.PutUint32(out[4:], uint32(len(out)-8))
	return out
}

func TestConvertWav(t *testing.T) {
	s, err := convertWav(wavFile(1, 1, 8, 22050, []byte{0x80, 0xFF, 0x00}))
	if err != nil {
		t.Fatal(err)
	}
	if string(s[0:4]) != "N32S" || s[5] != 0 || s[6] != 64 || s[7] != 48 || u32(s, 8) != 22050 || u32(s, 0x0C) != 3 ||
		u32(s, 0x14) != 0 || len(s) != sampleHeaderSize+4 {
		t.Errorf("8-bit header % x, size %d", s[0:0x20], len(s))
	}
	if !bytes.Equal(s[sampleHeaderSize:sampleHeaderSize+3], []byte{0x00, 0x7F, 0x80}) {
		t.Errorf("8-bit data %v (unsigned to signed)", s[sampleHeaderSize:])
	}
	s, err = convertWav(wavFile(1, 1, 16, 48000, []byte{0x34, 0x12, 0xFF, 0xFF}))
	if err != nil {
		t.Fatal(err)
	}
	if s[5] != 1 || u32(s, 0x0C) != 2 || !bytes.Equal(s[sampleHeaderSize:], []byte{0x34, 0x12, 0xFF, 0xFF}) {
		t.Errorf("16-bit % x", s)
	}

	for _, c := range []struct {
		wav  []byte
		want string
	}{
		{wavFile(1, 2, 16, 48000, nil), "2 channels: mono only"},
		{wavFile(3, 1, 32, 48000, nil), "format 3 not supported"},
		{wavFile(1, 1, 24, 48000, nil), "24 bits not supported"},
		{wavFile(1, 1, 8, 0, nil), "rate 0 Hz"},
		{wavFile(1, 1, 8, 192001, nil), "rate 192001 Hz"},
		{[]byte("RIFF\x00\x00\x00\x00AVI "), "not a WAV file"},
		{[]byte("RIFF\x00\x00\x00\x00WAVEfmt \x10\x00"), "WAV file without"},
		{[]byte("RIFF\x00\x00\x00\x00WAVEdata\x10\x00\x00\x00ab"), `"data" truncated`},
	} {
		if _, err := convertWav(c.wav); err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("%q: %v", c.want, err)
		}
	}
}

func TestPackConvertsAudio(t *testing.T) {
	mod := newMod("M.K.", 4).bytes()
	wav := wavFile(1, 1, 8, 8000, []byte{0x80})
	m := packDir(t, map[string][]byte{
		"game.rscv": testRscv(), "song.MOD": mod, "hit.wav": wav, "raw.bin": {1, 2, 3, 4},
	})
	m.Assets = []Asset{
		{Name: "SONG", Type: "ATRK", File: "song.MOD", Pan: "amiga"},
		{Name: "HIT", Type: "APCM", File: "hit.wav"},
		{Name: "RAW", Type: "ATRK", File: "raw.bin"},
	}
	if err := m.validate(); err != nil {
		t.Fatal(err)
	}
	cart, err := pack(m, time.Date(2026, 3, 1, 0, 0, 0, 0, time.UTC))
	if err != nil {
		t.Fatal(err)
	}
	track, _ := convertMod(mod, "amiga")
	sample, _ := convertWav(wav)
	for _, want := range [][]byte{track, sample} {
		if !bytes.Contains(cart, want) {
			t.Errorf("cartridge lacks the converted payload % x...", want[:8])
		}
	}

	bad := packDir(t, map[string][]byte{"game.rscv": testRscv(), "song.mod": []byte("short")})
	bad.Assets = []Asset{{Name: "SONG", Type: "ATRK", File: "song.mod"}}
	if _, err := pack(bad, time.Date(2026, 3, 1, 0, 0, 0, 0, time.UTC)); err == nil || !strings.Contains(err.Error(), `asset "SONG": song.mod: not a 31-instrument MOD`) {
		t.Errorf("bad mod: %v", err)
	}

	for _, c := range []struct {
		asset Asset
		want  string
	}{
		{Asset{Name: "A", Type: "APCM", File: "a.wav", Pan: "amiga"}, "pan is only for an ATRK asset"},
		{Asset{Name: "A", Type: "ATRK", File: "a.bin", Pan: "soft"}, "pan is only for an ATRK asset"},
		{Asset{Name: "A", Type: "ATRK", File: "a.mod", Pan: "hard"}, `pan must be "soft" or "amiga"`},
		{Asset{Name: "A", Type: "ATFM", File: "a.bin"}, `unknown type "ATFM"`},
		{Asset{Name: "A", Type: "ASMD", File: "a.bin"}, `unknown type "ASMD"`},
	} {
		m := packDir(t, nil)
		m.Assets = []Asset{c.asset}
		if err := m.validate(); err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("%q: %v", c.want, err)
		}
	}
}

// effectsMod is the fixture the chip test plays (tests/libvc/test_audio_mod.cpp): one channel used,
// speed 6, a finetuned sample, the effects of section 5 of 10-audio.md
func effectsMod() modFile {
	f := newMod("M.K.", 4)
	data := make([]byte, 64)
	for i := range data {
		data[i] = uint8(i * 2)
	}
	f.samples[1] = modSampleDef{words: 32, loopStart: 0, loopWords: 32, volume: 48, data: data}
	f.samples[2] = modSampleDef{words: 32, loopStart: 0, loopWords: 32, volume: 64, finetune: -2, data: data}
	f.patterns = append(f.patterns, make([][]modCell, modRows))
	for r := range f.patterns[1] {
		f.patterns[1][r] = make([]modCell, 4)
	}
	p := f.patterns[0]
	p[0][0] = modCell{428, 1, 0x0, 0x47}            // C-2 arpeggio
	p[1][0] = modCell{0, 0, 0x1, 0x03}              // porta up
	p[2][0] = modCell{0, 0, 0x2, 0x05}              // porta down
	p[3][0] = modCell{381, 0, 0x3, 0x04}            // tone porta to D-2
	p[4][0] = modCell{0, 0, 0x4, 0x46}              // vibrato
	p[5][0] = modCell{0, 0, 0xA, 0x02}              // volume slide down
	p[6][0] = modCell{0, 0, 0xE, 0x60}              // loop start
	p[7][0] = modCell{0, 0, 0xE, 0x61}              // loop once
	p[8][0] = modCell{214, 2, 0xE, 0xD2}            // finetuned C-3, delayed to tick 2
	p[9][0] = modCell{214, 2, 0xE, 0x93}            // retrigger every 3 ticks
	p[10][0] = modCell{214, 2, 0x9, 0x80}           // offset past the end: the loop
	p[11][0] = modCell{0, 0, 0xE, 0x85}             // marker 5
	p[12][0] = modCell{0, 0, 0xD, 0x10}             // break to row 10 of the next pattern
	f.patterns[1][10][0] = modCell{0, 0, 0xB, 0x02} // jump past the order list: the end
	f.orders = []int{0, 1}
	return f
}

// TestModEffectsGolden keeps tests/data/mod_effects.n32t, the chip test's input, the converter's output
func TestModEffectsGolden(t *testing.T) {
	track, err := convertMod(effectsMod().bytes(), "")
	if err != nil {
		t.Fatal(err)
	}
	path := filepath.Join("..", "..", "..", "..", "tests", "data", "mod_effects.n32t")
	if *updateGolden {
		if err := os.WriteFile(path, track, 0o644); err != nil {
			t.Fatal(err)
		}
	}
	golden, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("%v (run go test -update to write it)", err)
	}
	if !bytes.Equal(golden, track) {
		t.Errorf("%s differs from the converter's output (run go test -update)", path)
	}
}

// fmPatch is a valid N32F patch (10 3.7): algorithm 4, feedback 3, 4 operators at full level
func fmPatch() []byte {
	b := make([]byte, 0x3C)
	copy(b, "N32F")
	b[4] = 1
	b[5], b[6] = 4, 3
	for k := 0; k < 4; k++ {
		copy(b[0x0C+k*12:], []byte{0, 1, 0, 0, 31, 0, 0, 0, 15, 0, 0, 0})
	}
	return b
}

func TestCheckFmPatch(t *testing.T) {
	if err := checkFmPatch(fmPatch()); err != nil {
		t.Fatalf("valid patch: %v", err)
	}
	// the largest value of every field is accepted
	top := fmPatch()
	copy(top[5:], []byte{12, 7, 7, 7, 3, 0})
	for k := 0; k < 4; k++ {
		copy(top[0x0C+k*12:], []byte{3, 15, 7, 127, 31, 31, 31, 15, 15, 3, 1, 0})
	}
	if err := checkFmPatch(top); err != nil {
		t.Errorf("largest values: %v", err)
	}

	bad := []struct {
		at    int
		value uint8
		want  string
	}{
		{0, 'X', "not an N32F patch"},
		{4, 2, "version 2"},
		{5, 13, "algorithm 13"},
		{6, 8, "feedback 8"},
		{7, 8, "LFO speed 8"},
		{8, 8, "vibrato depth 8"},
		{9, 4, "tremolo depth 4"},
		{0x0A, 5, "macro count 5"},
		{0x0B, 1, "reserved byte 0x0B"},
	}
	fields := []string{"waveform", "MUL", "DT", "TL", "AR", "D1R", "D2R", "D1L", "RR", "KS", "AM"}
	max := []uint8{3, 15, 7, 127, 31, 31, 31, 15, 15, 3, 1}
	for k := 0; k < 4; k++ {
		for f := range fields {
			bad = append(bad, struct {
				at    int
				value uint8
				want  string
			}{0x0C + k*12 + f, max[f] + 1, fmt.Sprintf("operator %d %s %d", k+1, fields[f], max[f]+1)})
		}
		bad = append(bad, struct {
			at    int
			value uint8
			want  string
		}{0x0C + k*12 + 11, 1, fmt.Sprintf("operator %d reserved byte", k+1)})
	}
	for _, c := range bad {
		p := fmPatch()
		p[c.at] = c.value
		if err := checkFmPatch(p); err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("byte 0x%02X = %d: got %v, want %q", c.at, c.value, err, c.want)
		}
	}
	if err := checkFmPatch(fmPatch()[:0x3B]); err == nil || !strings.Contains(err.Error(), "shorter than the 60-byte header") {
		t.Errorf("short patch: %v", err)
	}
	if err := checkFmPatch(append(fmPatch(), make([]byte, audioRAMSize)...)); err == nil || !strings.Contains(err.Error(), "larger than Audio RAM") {
		t.Errorf("huge patch: %v", err)
	}
}

func TestPackChecksFmPatch(t *testing.T) {
	patch := fmPatch()
	m := packDir(t, map[string][]byte{"game.rscv": testRscv(), "bell.n32f": patch, "bad.n32f": []byte("N32X")})
	m.Assets = []Asset{{Name: "BELL", Type: "AIFM", File: "bell.n32f"}}
	cart, err := pack(m, time.Date(2026, 3, 1, 0, 0, 0, 0, time.UTC))
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Contains(cart, patch) {
		t.Error("cartridge lacks the patch, copied as it is")
	}
	m.Assets = []Asset{{Name: "BAD", Type: "AIFM", File: "bad.n32f"}}
	if _, err := pack(m, time.Date(2026, 3, 1, 0, 0, 0, 0, time.UTC)); err == nil || !strings.Contains(err.Error(), `asset "BAD": bad.n32f: `) {
		t.Errorf("bad patch: %v", err)
	}
}

// macroBytes lays out one macro (10 3.9): target, length, loop, release, values, padded to 4
func macroBytes(target, loop, release uint8, values ...int8) []byte {
	b := []byte{target, uint8(len(values)), loop, release}
	for _, v := range values {
		b = append(b, uint8(v))
	}
	for len(b)%4 != 0 {
		b = append(b, 0)
	}
	return b
}

// fmPatchWithMacros is a valid patch followed by `macros`, the macro count set
func fmPatchWithMacros(macros ...[]byte) []byte {
	p := fmPatch()
	p[0x0A] = uint8(len(macros))
	for _, m := range macros {
		p = append(p, m...)
	}
	return p
}

func TestCheckFmPatchMacros(t *testing.T) {
	long := make([]int8, 64)
	for i := range long {
		long[i] = 127
	}
	valid := fmPatchWithMacros(macroBytes(6, 63, 63, long...), macroBytes(0, 255, 255, 0, 64),
		macroBytes(1, 0, 2, -128, 127, 0), macroBytes(2, 255, 255, -5, 4, 3, 2, 1))
	if err := checkFmPatch(valid); err != nil {
		t.Fatalf("4 valid macros: %v", err)
	}
	if err := checkFmPatch(fmPatch()); err != nil {
		t.Fatalf("no macros: %v", err)
	}

	bad := []struct {
		macro []byte
		want  string
	}{
		{macroBytes(7, 255, 255, 1), "macro 1 target 7"},
		{[]byte{2, 0, 255, 255}, "macro 1 length 0"},
		{macroBytes(2, 255, 255, make([]int8, 65)...), "macro 1 length 65"},
		{macroBytes(2, 2, 255, 1, 2), "macro 1 loop 2"},
		{macroBytes(2, 255, 2, 1, 2), "macro 1 release 2"},
		{macroBytes(0, 255, 255, 65), "macro 1 volume value 65"},
		{macroBytes(0, 255, 255, -1), "macro 1 volume value -1"},
		{macroBytes(4, 255, 255, -128), "macro 1 TL value -128"},
	}
	for _, c := range bad {
		if err := checkFmPatch(fmPatchWithMacros(c.macro)); err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("% X: got %v, want %q", c.macro, err, c.want)
		}
	}
	// the second macro starts past the payload end
	short := fmPatchWithMacros(macroBytes(2, 255, 255, 1))
	short[0x0A] = 2
	if err := checkFmPatch(short); err == nil || !strings.Contains(err.Error(), "macro 2 past the end") {
		t.Errorf("missing macro: %v", err)
	}
	// the values of a macro cut short
	cut := fmPatchWithMacros(macroBytes(2, 255, 255, 1, 2, 3, 4, 5))
	if err := checkFmPatch(cut[:len(cut)-4]); err == nil || !strings.Contains(err.Error(), "macro 1 past the end") {
		t.Errorf("cut macro: %v", err)
	}
}

func TestCheckMacrosSample(t *testing.T) {
	// a sample's macros: volume, arpeggio, pitch only (no TL)
	data := append(macroBytes(0, 255, 0, 64, 0), macroBytes(2, 0, 255, -3)...)
	size, err := checkMacros(data, 2, false)
	if err != nil || size != len(data) {
		t.Fatalf("2 valid sample macros: size %d, %v", size, err)
	}
	if _, err := checkMacros(macroBytes(3, 255, 255, 0), 1, false); err == nil || !strings.Contains(err.Error(), "macro 1 target 3, at most 2") {
		t.Errorf("TL on a sample: %v", err)
	}
	if _, err := checkMacros(macroBytes(3, 255, 255, 0), 1, true); err != nil {
		t.Errorf("TL on an FM patch: %v", err)
	}
}
