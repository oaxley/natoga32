// Tests of the MPUC assets (11 3.12, 3.13)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"bytes"
	"strings"
	"testing"
	"time"
)

// testMpuc returns a payload: two P words, then X words 16-17, then Y word 0
func testMpuc() []byte {
	return concat(
		section(0x01, 0x0, 16, bytes.Repeat([]byte{0x51}, 16)),
		section(0x02, 0x1_0040, 8, []byte{0, 0, 0x80, 0x3F, 0, 0, 0, 0x40}),
		section(0x03, 0x2_0000, 4, []byte{0, 0, 0, 0x3F}),
	)
}

func TestCheckMpucValid(t *testing.T) {
	for name, b := range map[string][]byte{
		"sample": testMpuc(),
		"empty":  nil,
		"full memories": concat(section(0x01, 0x0, 0x8000, make([]byte, 0x8000)),
			section(0x02, 0x1_0000, 0x1_0000, make([]byte, 0x1_0000)),
			section(0x03, 0x2_0000, 0x1_0000, make([]byte, 0x1_0000))),
		"zero size":           section(0x02, 0x1_0000, 0, nil),
		"adjacent":            concat(section(0x02, 0x1_0000, 4, make([]byte, 4)), section(0x02, 0x1_0004, 4, make([]byte, 4))),
		"same address, X / Y": concat(section(0x02, 0x1_0000, 4, make([]byte, 4)), section(0x03, 0x2_0000, 4, make([]byte, 4))),
	} {
		if err := checkMpuc(b); err != nil {
			t.Errorf("%s: %v", name, err)
		}
	}
}

func TestCheckMpucErrors(t *testing.T) {
	for _, tc := range []struct {
		name string
		data []byte
		want string
	}{
		{"short header", []byte{1, 0, 0}, "section 0 runs past the end"},
		{"short data", section(0x01, 0x0, 16, make([]byte, 8)), "section 0 runs past the end"},
		{"kind 0", section(0x00, 0x0, 0, nil), "unknown kind 0x00"},
		{"kind 4 (RSCV .bss style)", section(0x04, 0x0, 0, nil), "unknown kind 0x04"},
		{"reserved", func() []byte { b := section(0x02, 0x1_0000, 0, nil); b[3] = 1; return b }(), "reserved fields"},
		{"P past its end", section(0x01, 0x7FF8, 16, make([]byte, 16)), "is outside P 0x00000-0x07FFF"},
		{"X below X", section(0x02, 0x0_FFFC, 4, make([]byte, 4)), "is outside X"},
		{"Y past its end", section(0x03, 0x2_FFFC, 8, make([]byte, 8)), "is outside Y"},
		{"X in Y", section(0x02, 0x2_0000, 4, make([]byte, 4)), "is outside X"},
		{"P half word", section(0x01, 0x4, 8, make([]byte, 8)), "not whole 8-byte words"},
		{"P size", section(0x01, 0x0, 12, make([]byte, 12)), "not whole 8-byte words"},
		{"X size", section(0x02, 0x1_0000, 6, make([]byte, 6)), "not whole 4-byte words"},
		{"overlap", concat(section(0x01, 0x0, 16, make([]byte, 16)), section(0x02, 0x1_0000, 4, make([]byte, 4)),
			section(0x01, 0x8, 8, make([]byte, 8))), "section 2 overlaps section 0"},
	} {
		err := checkMpuc(tc.data)
		if err == nil || !strings.Contains(err.Error(), tc.want) {
			t.Errorf("%s: err = %v, want %q", tc.name, err, tc.want)
		}
	}
}

func TestPackTwoMpuc(t *testing.T) {
	m := packDir(t, map[string][]byte{"game.rscv": testRscv(), "3d.mpuc": testMpuc(), "phys.mpuc": section(0x01, 0x0, 8, make([]byte, 8)),
		"tiles.bin": {1}})
	m.Assets = []Asset{
		{Name: "MPU_3D", Type: "MPUC", File: "3d.mpuc", Boot: true},
		{Name: "TILES", Type: "TILS", File: "tiles.bin"},
		{Name: "MPU_PHYSICS", Type: "MPUC", File: "phys.mpuc"},
	}
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	c := readCart(t, file)
	var types []string
	for _, ch := range c.chunks {
		types = append(types, ch.typ)
	}
	if got := strings.Join(types, " "); got != "IHDR INDX RSCV MPUC TILS MPUC IEND" {
		t.Fatalf("chunk order %s", got)
	}
	if e := c.indx[1]; e.typ != "MPUC" || e.id != 1 || e.flags != 1 {
		t.Errorf("INDX 1 = %+v", e)
	}
	if e := c.indx[3]; e.typ != "MPUC" || e.id != 3 || e.flags != 0 {
		t.Errorf("INDX 3 = %+v", e)
	}
	if want := append(make([]byte, assetHeadSize), testMpuc()...); !bytes.Equal(c.chunks[3].data, want) {
		t.Error("MPUC data: 8 zero bytes, then the payload as written")
	}
	inc := string(assetsInc(m, "game.json"))
	for _, want := range []string{".equ ASSET_MPU_3D, 1\n", ".equ ASSET_MPU_PHYSICS, 3\n"} {
		if !strings.Contains(inc, want) {
			t.Errorf("missing %q in\n%s", want, inc)
		}
	}
}

func TestPackMpucErrors(t *testing.T) {
	for _, tc := range []struct {
		name  string
		asset Asset
		file  []byte
		want  string
	}{
		{"bad kind", Asset{Name: "M", Type: "MPUC", File: "m.mpuc"}, section(0x04, 0, 0, nil),
			`asset "M": m.mpuc: MPUC: section 0: unknown kind 0x04`},
		{"past its memory", Asset{Name: "M", Type: "MPUC", File: "m.mpuc"}, section(0x03, 0x2_FFFC, 8, make([]byte, 8)),
			"is outside Y"},
		{"slot", Asset{Name: "M", Type: "MPUC", File: "m.mpuc", Slot: 1}, testMpuc(), "slot, format and count of an MPUC asset must be 0"},
		{"format", Asset{Name: "M", Type: "MPUC", File: "m.mpuc", Format: 1}, testMpuc(), "must be 0"},
		{"count", Asset{Name: "M", Type: "MPUC", File: "m.mpuc", Count: 1}, testMpuc(), "must be 0"},
	} {
		m := packDir(t, map[string][]byte{"game.rscv": testRscv(), "m.mpuc": tc.file})
		m.Assets = []Asset{tc.asset}
		err := m.validate()
		if err == nil {
			_, err = pack(m, time.Now())
		}
		if err == nil || !strings.Contains(err.Error(), tc.want) {
			t.Errorf("%s: err = %v, want %q", tc.name, err, tc.want)
		}
	}
}
