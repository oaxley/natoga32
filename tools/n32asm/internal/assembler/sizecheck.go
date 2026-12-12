// Section size checks for the NATOGA32 assembler
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package assembler

import (
	"fmt"

	"github.com/natoga32/n32asm/internal/section"
)

// sectionLimits gives the window of each section, in memory map order
var sectionLimits = []struct {
	name        string
	start, size int64
}{
	{".rom", MMAP_ROM_SEGMENT, MMAP_ROM_SIZE},
	{".bss", MMAP_BSS_SEGMENT, MMAP_BSS_SIZE},
	{".rodata", MMAP_RODATA_SEGMENT, MMAP_RODATA_SIZE},
	{".data", MMAP_DATA_SEGMENT, MMAP_DATA_SIZE},
	{".text", MMAP_TEXT_SEGMENT, MMAP_TEXT_SIZE},
}

// checkSectionSizes returns an error when a section grows past the end of
// its memory map window (from its base, which --sections may move up), so
// it never spills into the next section
func checkSectionSizes(sections *section.Manager) error {
	for _, l := range sectionLimits {
		sec := sections.Get(l.name)
		end := l.start + l.size
		if sec == nil || sec.Size <= end-sec.BaseAddr {
			continue
		}
		return fmt.Errorf("section %s is %d bytes, exceeds its %dMiB window (0x%08X-0x%08X)",
			l.name, sec.Size, l.size/(1024*1024), l.start, end-1)
	}
	return nil
}
