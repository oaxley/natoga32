// Reading an MPUC payload back, and its listing (n32mpu -d)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package asm

import (
	"encoding/binary"
	"fmt"
	"strings"

	"github.com/natoga32/n32mpu/internal/isa"
)

// ReadMPUC reads an MPUC payload into an image. It checks what n32pack
// checks (11 3.13): the section list is well formed, the kinds are 1 to 3,
// the reserved bytes are 0, each section is inside its memory, on a word
// boundary, and no word is written twice.
func ReadMPUC(b []byte) (*Image, error) {
	img := newImage()
	for off := 0; off < len(b); {
		if len(b)-off < SectionHeaderSize {
			return nil, fmt.Errorf("offset 0x%X: truncated section header", off)
		}
		kind := b[off]
		addr := binary.LittleEndian.Uint32(b[off+4:])
		size := binary.LittleEndian.Uint32(b[off+8:])
		if b[off+1] != 0 || b[off+2] != 0 || b[off+3] != 0 {
			return nil, fmt.Errorf("offset 0x%X: flags and reserved bytes must be 0", off)
		}
		if kind < KindP || kind > KindY {
			return nil, fmt.Errorf("offset 0x%X: section kind 0x%02X (1 P, 2 X, 3 Y)", off, kind)
		}
		m := Memory(kind - KindP)
		wb := uint32(m.WordBytes())
		base := m.DevOffset()
		limit := uint64(base) + uint64(m.Words())*uint64(wb)
		if addr < base || uint64(addr)+uint64(size) > limit || (addr-base)%wb != 0 || size%wb != 0 {
			return nil, fmt.Errorf("offset 0x%X: %s section 0x%X + %d is not whole words inside 0x%X-0x%X",
				off, strings.ToUpper(m.Name()), addr, size, base, limit-1)
		}
		data := off + SectionHeaderSize
		if uint64(len(b)-data) < uint64(size) {
			return nil, fmt.Errorf("offset 0x%X: section data truncated", off)
		}
		first := int((addr - base) / wb)
		for i := 0; i < int(size/wb); i++ {
			w := first + i
			if img.Used[m][w] {
				return nil, fmt.Errorf("offset 0x%X: %s word %d is in two sections", off, m.Name(), w)
			}
			img.Used[m][w] = true
			if wb == 8 {
				img.Words[m][w] = binary.LittleEndian.Uint64(b[data+8*i:])
			} else {
				img.Words[m][w] = uint64(binary.LittleEndian.Uint32(b[data+4*i:]))
			}
		}
		off = data + int(size)
	}
	return img, nil
}

// Listing writes the words of an image: P disassembled, X and Y in hex
// with their float value. An illegal P word is listed with its reason.
func Listing(img *Image) string {
	var sb strings.Builder
	for m := MemP; m < memCount; m++ {
		cur := -2
		for a, used := range img.Used[m] {
			if !used {
				continue
			}
			if a != cur+1 {
				fmt.Fprintf(&sb, "\n        .%s\n        .org %d\n", m.Name(), a)
			}
			cur = a
			w := img.Words[m][a]
			if m == MemP {
				text, err := isa.Disasm(w)
				if err != nil {
					text = fmt.Sprintf(".illegal              ; %v", err)
				}
				fmt.Fprintf(&sb, "%4d  %016X  %s\n", a, w, text)
				continue
			}
			v := uint32(w)
			if f, ok := isa.FloatText(v); ok {
				fmt.Fprintf(&sb, "%5d  .word 0x%08X  ; %d, %s\n", a, v, int32(v), f)
			} else {
				fmt.Fprintf(&sb, "%5d  .word 0x%08X  ; %d\n", a, v, int32(v))
			}
		}
	}
	return strings.TrimPrefix(sb.String(), "\n")
}
