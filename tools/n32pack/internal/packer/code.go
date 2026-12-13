// CODE assets (code modules) and the manifest overlay check (14 3.10, 3.15)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"fmt"
	"strconv"
	"strings"
)

// Overlay is the manifest "overlay": the start of the overlay part of each
// section window ("0x…"); a module is assembled at these starts, and the main
// program must end before them. Each key is optional.
type Overlay struct {
	Text   string `json:"text"`
	Data   string `json:"data"`
	Rodata string `json:"rodata"`
	Bss    string `json:"bss"`
}

// overlayKeys are the manifest keys of the overlay, by section kind
var overlayKeys = []struct {
	key  string
	kind uint8
}{{"text", kindText}, {"data", kindData}, {"rodata", kindRodata}, {"bss", kindBss}}

// value returns the manifest value of a key
func (o *Overlay) value(kind uint8) string {
	switch kind {
	case kindText:
		return o.Text
	case kindData:
		return o.Data
	case kindRodata:
		return o.Rodata
	}
	return o.Bss
}

// starts returns the overlay start of each given kind; each must be "0x…",
// 4-byte aligned and inside the window of its kind (start < window end)
func (o *Overlay) starts() (map[uint8]uint32, error) {
	starts := map[uint8]uint32{}
	if o == nil {
		return starts, nil
	}
	for _, k := range overlayKeys {
		s := o.value(k.kind)
		if s == "" {
			continue
		}
		if !strings.HasPrefix(s, "0x") && !strings.HasPrefix(s, "0X") {
			return nil, fmt.Errorf("overlay %s %q must be a hexadecimal address \"0x…\"", k.key, s)
		}
		v, err := strconv.ParseUint(s[2:], 16, 32)
		if err != nil {
			return nil, fmt.Errorf("overlay %s %q must be a hexadecimal address \"0x…\"", k.key, s)
		}
		if v%4 != 0 {
			return nil, fmt.Errorf("overlay %s 0x%08X is not 4-byte aligned", k.key, v)
		}
		reg := regions[k.kind]
		if v < reg.start || v >= reg.end {
			return nil, fmt.Errorf("overlay %s 0x%08X is outside the %s window 0x%08X-0x%08X",
				k.key, v, reg.name, reg.start, reg.end-1)
		}
		starts[k.kind] = uint32(v)
	}
	return starts, nil
}

// checkCode checks a CODE payload: a section list in the RSCV format (.text not
// required), each section starting at or after the overlay start of its kind
func checkCode(payload []byte, overlay map[uint8]uint32) error {
	sections, err := parseSectionList(payload, "CODE", false)
	if err != nil {
		return err
	}
	for n, sec := range sections {
		if start, ok := overlay[sec.Kind]; ok && sec.Addr < start {
			return fmt.Errorf("CODE: section %d (%s at 0x%08X) starts before its overlay start 0x%08X",
				n, regions[sec.Kind].name, sec.Addr, start)
		}
	}
	return nil
}

// checkResident checks that each RSCV section ends at or before the overlay
// start of its kind; a section of size 0 holds nothing and never fails
func checkResident(sections []Section, overlay map[uint8]uint32) error {
	for n, sec := range sections {
		start, ok := overlay[sec.Kind]
		if ok && sec.Size != 0 && uint64(sec.Addr)+uint64(sec.Size) > uint64(start) {
			return fmt.Errorf("RSCV: section %d ends past its overlay start 0x%08X", n, start)
		}
	}
	return nil
}
