// .WAV to N32S sample conversion for the NATOGA32 cartridge packer (10 3.8)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"encoding/binary"
	"errors"
	"fmt"
)

const (
	wavFormatPCM     = 1
	wavRateMax       = 192_000
	wavDefaultVolume = 64
	wavBaseNote      = 48
)

// convertWav turns a mono 8 or 16-bit PCM .WAV file into an N32S sample: base note 48 at the file's rate,
// volume 64, no loop (10 3.8). Stereo and other formats are refused
func convertWav(wav []byte) ([]byte, error) {
	if len(wav) < 12 || string(wav[0:4]) != "RIFF" || string(wav[8:12]) != "WAVE" {
		return nil, errors.New("not a WAV file: no RIFF/WAVE header")
	}
	var (
		haveFormat             bool
		format, channels, bits uint16
		rate                   uint32
		data                   []byte
		haveData               bool
	)
	for at := 12; at+8 <= len(wav); {
		id := string(wav[at : at+4])
		size := int(binary.LittleEndian.Uint32(wav[at+4:]))
		body := at + 8
		if size < 0 || body+size > len(wav) {
			return nil, fmt.Errorf("WAV chunk %q truncated", id)
		}
		switch id {
		case "fmt ":
			if size < 16 {
				return nil, errors.New("WAV fmt chunk too short")
			}
			f := wav[body:]
			format = binary.LittleEndian.Uint16(f[0:])
			channels = binary.LittleEndian.Uint16(f[2:])
			rate = binary.LittleEndian.Uint32(f[4:])
			bits = binary.LittleEndian.Uint16(f[14:])
			haveFormat = true
		case "data":
			data = wav[body : body+size]
			haveData = true
		}
		at = body + size + size%2 // chunks are padded to 2 bytes
	}
	if !haveFormat || !haveData {
		return nil, errors.New("WAV file without a fmt or data chunk")
	}
	if format != wavFormatPCM {
		return nil, fmt.Errorf("WAV format %d not supported: PCM only", format)
	}
	if channels != 1 {
		return nil, fmt.Errorf("WAV file has %d channels: mono only", channels)
	}
	if bits != 8 && bits != 16 {
		return nil, fmt.Errorf("WAV sample size %d bits not supported: 8 or 16", bits)
	}
	if rate < 1 || rate > wavRateMax {
		return nil, fmt.Errorf("WAV rate %d Hz: must be 1 to 192000", rate)
	}

	var frames []byte
	var n32format uint8
	if bits == 8 {
		// WAV 8-bit is unsigned, N32S signed
		frames = make([]byte, len(data))
		for i, b := range data {
			frames[i] = b ^ 0x80
		}
	} else {
		n32format = 1
		frames = data[:len(data)&^1]
	}
	length := len(frames) / int(n32format+1)
	out := make([]byte, sampleHeaderSize, sampleHeaderSize+len(frames)+3)
	writeSampleHeader(out, sampleHeader{
		format: n32format, volume: wavDefaultVolume, baseNote: wavBaseNote, rate: rate, length: uint32(length),
	})
	out = append(out, frames...)
	for len(out)%4 != 0 {
		out = append(out, 0)
	}
	if len(out) > audioRAMSize {
		return nil, fmt.Errorf("the converted sample is %d bytes, over the 1 MiB of Audio RAM", len(out))
	}
	return out, nil
}
