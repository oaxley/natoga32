// MPUC assets: MPU programs written by n32mpu -f mpuc (11 3.12, 3.13)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"encoding/binary"
	"fmt"
)

// MPU memories of an MPUC section: kind, name, DMA device offset, words, word size
var mpuMemories = map[uint8]struct {
	name  string
	base  uint32
	words uint32
	wsize uint32
}{
	0x01: {"P", 0x0_0000, 4096, 8},
	0x02: {"X", 0x1_0000, 16384, 4},
	0x03: {"Y", 0x2_0000, 16384, 4},
}

// checkMpuc checks an MPUC payload: a section list in the RSCV format, kinds
// 1 (P), 2 (X), 3 (Y), each section whole words inside its memory, no word
// written by two sections
func checkMpuc(data []byte) error {
	type span struct{ kind, start, end uint32 }
	var spans []span
	for off, n := uint64(0), 0; off < uint64(len(data)); n++ {
		rest := uint64(len(data)) - off
		if rest < rscvHeaderSize {
			return fmt.Errorf("MPUC: section %d runs past the end of the payload", n)
		}
		h := data[off : off+rscvHeaderSize]
		kind, addr, size := h[0], binary.LittleEndian.Uint32(h[4:]), binary.LittleEndian.Uint32(h[8:])
		mem, ok := mpuMemories[kind]
		if !ok {
			return fmt.Errorf("MPUC: section %d: unknown kind 0x%02X (1 P, 2 X, 3 Y)", n, kind)
		}
		if h[1] != 0 || h[2] != 0 || h[3] != 0 {
			return fmt.Errorf("MPUC: section %d: reserved fields must be 0", n)
		}
		total := uint64(rscvHeaderSize) + align4(uint64(size))
		if total > rest {
			return fmt.Errorf("MPUC: section %d runs past the end of the payload", n)
		}
		limit := uint64(mem.base) + uint64(mem.words)*uint64(mem.wsize)
		end := uint64(addr) + uint64(size)
		if addr < mem.base || end > limit {
			return fmt.Errorf("MPUC: section %d (%s at 0x%05X, %d bytes) is outside %s 0x%05X-0x%05X",
				n, mem.name, addr, size, mem.name, mem.base, limit-1)
		}
		if (addr-mem.base)%mem.wsize != 0 || size%mem.wsize != 0 {
			return fmt.Errorf("MPUC: section %d (%s at 0x%05X, %d bytes) is not whole %d-byte words",
				n, mem.name, addr, size, mem.wsize)
		}
		s := span{uint32(kind), addr, uint32(end)}
		for k, prev := range spans {
			if prev.kind == s.kind && s.start < prev.end && prev.start < s.end {
				return fmt.Errorf("MPUC: section %d overlaps section %d", n, k)
			}
		}
		spans = append(spans, s)
		off += total
	}
	return nil
}
