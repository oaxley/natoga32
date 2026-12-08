// AIFM assets: FM patches in the N32F format, checked and copied as they are (10 3.7)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"errors"
	"fmt"
)

const (
	fmPatchHeaderSize = 0x0C
	fmPatchOpSize     = 12
	fmPatchSize       = fmPatchHeaderSize + 4*fmPatchOpSize // 0x3C, macros follow
	fmPatchVersion    = 1

	macroHeaderSize = 4
	macroLengthMax  = 64
	macroNone       = 255 // no loop / no release point
	macroVolume     = 0
	macroPitch      = 2 // the last target a sample may use
	macroTL1        = 3
	macroTL4        = 6
	macroVolumeMax  = 64
	macroTLMax      = 127
)

// largest value of each N32F header byte from +0x05: algorithm, feedback, LFO speed, PMS, AMS, macro count
var fmHeaderFields = []struct {
	name string
	max  uint8
}{
	{"algorithm", 12}, {"feedback", 7}, {"LFO speed", 7}, {"vibrato depth", 7}, {"tremolo depth", 3},
	{"macro count", 4},
}

// largest value of each operator field, in N32F order (10 3.7)
var fmOpFields = []struct {
	name string
	max  uint8
}{
	{"waveform", 3}, {"MUL", 15}, {"DT", 7}, {"TL", 127}, {"AR", 31}, {"D1R", 31}, {"D2R", 31},
	{"D1L", 15}, {"RR", 15}, {"KS", 3}, {"AM", 1},
}

// checkFmPatch checks an AIFM payload as the chip does at key on (code 2 cases of 10 3.7): magic,
// version, every header and operator field in range, reserved bytes 0, then the macros after +0x3C.
func checkFmPatch(data []byte) error {
	if len(data) < fmPatchSize {
		return fmt.Errorf("FM patch shorter than the %d-byte header", fmPatchSize)
	}
	if len(data) > audioRAMSize {
		return errors.New("FM patch larger than Audio RAM")
	}
	if string(data[0:4]) != "N32F" {
		return errors.New("not an N32F patch")
	}
	if data[4] != fmPatchVersion {
		return fmt.Errorf("N32F version %d, want %d", data[4], fmPatchVersion)
	}
	for i, f := range fmHeaderFields {
		if v := data[5+i]; v > f.max {
			return fmt.Errorf("N32F %s %d, at most %d", f.name, v, f.max)
		}
	}
	if data[0x0B] != 0 {
		return errors.New("N32F reserved byte 0x0B not 0")
	}
	for k := 0; k < 4; k++ {
		op := data[fmPatchHeaderSize+k*fmPatchOpSize:]
		for i, f := range fmOpFields {
			if op[i] > f.max {
				return fmt.Errorf("N32F operator %d %s %d, at most %d", k+1, f.name, op[i], f.max)
			}
		}
		if op[len(fmOpFields)] != 0 {
			return fmt.Errorf("N32F operator %d reserved byte not 0", k+1)
		}
	}
	if _, err := checkMacros(data[fmPatchSize:], int(data[0x0A]), true); err != nil {
		return fmt.Errorf("N32F %w", err)
	}
	return nil
}

// checkMacros checks `count` macros at the start of data as the chip does (10 3.9): target (TL only
// when fm), length 1-64, loop and release below the length or 255, volume values 0-64, TL values
// 0-127, each macro inside data. It returns the size of the macros, each padded to 4 bytes.
func checkMacros(data []byte, count int, fm bool) (int, error) {
	at := 0
	targetMax := uint8(macroPitch)
	if fm {
		targetMax = macroTL4
	}
	for m := 1; m <= count; m++ {
		if at+macroHeaderSize > len(data) {
			return 0, fmt.Errorf("macro %d past the end", m)
		}
		target, length, loop, release := data[at], int(data[at+1]), data[at+2], data[at+3]
		switch {
		case target > targetMax:
			return 0, fmt.Errorf("macro %d target %d, at most %d", m, target, targetMax)
		case length < 1 || length > macroLengthMax:
			return 0, fmt.Errorf("macro %d length %d, must be 1-%d", m, length, macroLengthMax)
		case loop != macroNone && int(loop) >= length:
			return 0, fmt.Errorf("macro %d loop %d, must be below the length %d or 255", m, loop, length)
		case release != macroNone && int(release) >= length:
			return 0, fmt.Errorf("macro %d release %d, must be below the length %d or 255", m, release, length)
		}
		if at+macroHeaderSize+length > len(data) {
			return 0, fmt.Errorf("macro %d past the end", m)
		}
		for _, b := range data[at+macroHeaderSize : at+macroHeaderSize+length] {
			v := int(int8(b))
			if target == macroVolume && (v < 0 || v > macroVolumeMax) {
				return 0, fmt.Errorf("macro %d volume value %d, must be 0-%d", m, v, macroVolumeMax)
			}
			if target >= macroTL1 && (v < 0 || v > macroTLMax) {
				return 0, fmt.Errorf("macro %d TL value %d, must be 0-%d", m, v, macroTLMax)
			}
		}
		at += (macroHeaderSize + length + 3) &^ 3
	}
	return at, nil
}
