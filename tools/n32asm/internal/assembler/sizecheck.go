// Section size checks for the NATOGA32 assembler
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package assembler

import (
	"fmt"

	"github.com/natoga32/n32asm/internal/section"
)

// checkSectionSizes returns an error when a section grows past the end of
// its memory map window (from its base, which --sections may move up), so
// it never spills into the next section
func checkSectionSizes(sections *section.Manager) error {
	windows := append([]sectionWindow{{"", ".rom", MMAP_ROM_SEGMENT, MMAP_ROM_SEGMENT + MMAP_ROM_SIZE}}, sectionWindows...)
	for _, w := range windows {
		sec := sections.Get(w.name)
		if sec == nil || sec.Size <= w.end-sec.BaseAddr {
			continue
		}
		return fmt.Errorf("section %s is %d bytes, exceeds its %dMiB window (0x%08X-0x%08X)",
			w.name, sec.Size, (w.end-w.start)/(1024*1024), w.start, w.end-1)
	}
	return nil
}
