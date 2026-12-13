// --sections: the load addresses of the sections of a code module
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package assembler

import (
	"fmt"
	"strconv"
	"strings"

	"github.com/natoga32/n32asm/internal/section"
)

// sectionBases holds the load address of each cartridge section
type sectionBases struct{ text, data, rodata, bss int64 }

// sectionWindow is the memory map window a section must stay in
type sectionWindow struct {
	key        string // --sections key
	name       string // section name
	start, end int64  // end is the first address past the window
}

// sectionWindows lists the windows of the cartridge sections: --sections
// places a section in it, and checkSectionSizes keeps it there
var sectionWindows = []sectionWindow{
	{"text", ".text", MMAP_CODE, MMAP_CODE + MMAP_CODE_SIZE},
	{"data", ".data", MMAP_DATA, MMAP_DATA + MMAP_DATA_SIZE},
	{"rodata", ".rodata", MMAP_RODATA, MMAP_RODATA + MMAP_RODATA_SIZE},
	{"bss", ".bss", MMAP_BSS, MMAP_BSS + MMAP_BSS_SIZE},
}

// defaultBases returns the start of each window: the bases of a program
func defaultBases() sectionBases {
	return sectionBases{
		text:   MMAP_TEXT_SEGMENT,
		data:   MMAP_DATA_SEGMENT,
		rodata: MMAP_RODATA_SEGMENT,
		bss:    MMAP_BSS_SEGMENT,
	}
}

// field returns the base of key in b
func (b *sectionBases) field(key string) *int64 {
	switch key {
	case "text":
		return &b.text
	case "data":
		return &b.data
	case "rodata":
		return &b.rodata
	case "bss":
		return &b.bss
	}
	return nil
}

// parseSections reads a --sections value: comma separated key=address
// pairs (keys text, data, rodata, bss). A key left out keeps its window
// start; each address is a multiple of 4 inside its window.
func parseSections(s string) (sectionBases, error) {
	bases := defaultBases()
	if strings.TrimSpace(s) == "" {
		return bases, nil
	}
	seen := map[string]bool{}
	for _, item := range strings.Split(s, ",") {
		item = strings.TrimSpace(item)
		key, value, ok := strings.Cut(item, "=")
		if !ok {
			return bases, fmt.Errorf("--sections: '%s' is not key=address", item)
		}
		key, value = strings.TrimSpace(key), strings.TrimSpace(value)
		var win *sectionWindow
		for i := range sectionWindows {
			if sectionWindows[i].key == key {
				win = &sectionWindows[i]
			}
		}
		if win == nil {
			return bases, fmt.Errorf("--sections: unknown key '%s' (use text, data, rodata, bss)", key)
		}
		if seen[key] {
			return bases, fmt.Errorf("--sections: key '%s' given twice", key)
		}
		seen[key] = true
		addr, err := strconv.ParseInt(value, 0, 64)
		if err != nil {
			return bases, fmt.Errorf("--sections: bad address '%s' for %s", value, key)
		}
		if addr < win.start || addr >= win.end {
			return bases, fmt.Errorf("--sections: %s=0x%08X is outside the %s window (0x%08X-0x%08X)",
				key, addr, win.name, win.start, win.end-1)
		}
		if addr%4 != 0 {
			return bases, fmt.Errorf("--sections: %s=0x%08X is not a multiple of 4", key, addr)
		}
		*bases.field(key) = addr
	}
	return bases, nil
}

// newSectionManagerAt returns a section manager with the sections at b
// (.rom stays at MMAP_ROM_SEGMENT)
func newSectionManagerAt(b sectionBases) *section.Manager {
	sections := section.NewManager()
	sections.SetBaseAddresses(b.text, b.data, b.bss, MMAP_ROM_SEGMENT, b.rodata)
	return sections
}
