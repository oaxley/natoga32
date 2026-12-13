// Tests for --sections
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package assembler

import (
	"fmt"
	"strings"
	"testing"
)

func TestParseSections(t *testing.T) {
	def := defaultBases()
	if def != (sectionBases{MMAP_CODE, MMAP_DATA, MMAP_RODATA, MMAP_BSS}) {
		t.Fatalf("defaultBases = %+v, want the window starts", def)
	}
	ok := []struct {
		in   string
		want sectionBases
	}{
		{"", def},
		{"text=0x01C00000", sectionBases{0x01C00000, def.data, def.rodata, def.bss}},
		{"bss=0x01000100,rodata=0x01200200,text=0x01C00000,data=0x01500000",
			sectionBases{0x01C00000, 0x01500000, 0x01200200, 0x01000100}},
		{"data=20971776", sectionBases{def.text, 20971776, def.rodata, def.bss}}, // 0x01400100
		{" text = 0x01C00000 , data=0x01500000 ", sectionBases{0x01C00000, 0x01500000, def.rodata, def.bss}},
	}
	for _, c := range ok {
		got, err := parseSections(c.in)
		if err != nil {
			t.Errorf("parseSections(%q): %v", c.in, err)
			continue
		}
		if got != c.want {
			t.Errorf("parseSections(%q) = %+v, want %+v", c.in, got, c.want)
		}
	}

	codeEnd := int64(MMAP_CODE + MMAP_CODE_SIZE)
	bad := []struct{ in, want string }{
		{"foo=1", "unknown key 'foo'"},
		{"text=0x01C00000,text=0x01C00100", "key 'text' given twice"},
		{"text", "'text' is not key=address"},
		{"text=0x01C00000,", "'' is not key=address"},
		{"text=zz", "bad address 'zz' for text"},
		{"text=0x01000000", "text=0x01000000 is outside the .text window (0x01A00000-0x01FFFFFF)"},
		{fmt.Sprintf("text=%d", codeEnd), "text=0x02000000 is outside the .text window"},
		{"data=0x01400002", "data=0x01400002 is not a multiple of 4"},
	}
	for _, c := range bad {
		_, err := parseSections(c.in)
		if err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("parseSections(%q): got %v, want an error with %q", c.in, err, c.want)
		}
	}
}

func TestNewSectionManagerAt(t *testing.T) {
	b := sectionBases{0x01C00000, 0x01500000, 0x01200100, 0x01000100}
	m := newSectionManagerAt(b)
	for name, want := range map[string]int64{
		".text": 0x01C00000, ".data": 0x01500000, ".rodata": 0x01200100, ".bss": 0x01000100, ".rom": MMAP_ROM_SEGMENT,
	} {
		if got := m.Get(name).BaseAddr; got != want {
			t.Errorf("%s base = 0x%08X, want 0x%08X", name, got, want)
		}
	}
}

func TestSizeCheckWithBase(t *testing.T) {
	codeEnd := int64(MMAP_CODE + MMAP_CODE_SIZE)
	b := defaultBases()
	b.text = codeEnd - 8
	sections := newSectionManagerAt(b)
	sections.Get(".text").Size = 8
	if err := checkSectionSizes(sections); err != nil {
		t.Errorf("8 bytes up to the window end must fit: %v", err)
	}
	sections.Get(".text").Size = 12
	err := checkSectionSizes(sections)
	want := fmt.Sprintf("section .text is 12 bytes, exceeds its 6MiB window (0x01A00000-0x%08X)", codeEnd-1)
	if err == nil || err.Error() != want {
		t.Errorf("got %v, want %q", err, want)
	}
}

// a module (--sections given) may have no code: only data
func TestBuildRscvModuleWithoutText(t *testing.T) {
	sections := newMappedSections()
	sections.Get(".data").Emit([]byte{1, 2, 3, 4})
	if _, err := buildRscvModule(sections, true); err != nil {
		t.Errorf("data-only module: %v", err)
	}
	if _, err := buildRscvModule(sections, false); err == nil || !strings.Contains(err.Error(), "no .text section") {
		t.Errorf("a program still needs .text, got: %v", err)
	}
}
