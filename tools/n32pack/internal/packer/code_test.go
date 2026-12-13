// Tests of the CODE assets (code modules) and the manifest overlay check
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

// testModule returns the section list of a module at the overlay starts of testOverlay
func testModule() []byte {
	return concat(
		section(kindText, 0x01C00000, 8, make([]byte, 8)),
		section(kindData, 0x01600000, 4, []byte{1, 2, 3, 4}),
	)
}

// testOverlay is the overlay of the pack tests: above the sections of testRscv
func testOverlay() *Overlay {
	return &Overlay{Text: "0x01C00000", Data: "0x01600000", Rodata: "0x01300000", Bss: "0x01100000"}
}

func TestCheckCodeValid(t *testing.T) {
	cases := []struct {
		name string
		data []byte
	}{
		{"data only", section(kindData, 0x01400000, 4, []byte{1, 2, 3, 4})},
		{"all four kinds", concat(
			section(kindText, 0x01A00000, 4, []byte{1, 2, 3, 4}),
			section(kindData, 0x01400000, 4, []byte{1, 2, 3, 4}),
			section(kindRodata, 0x01200000, 4, []byte{1, 2, 3, 4}),
			section(kindBss, 0x01000000, 64, nil))},
		{"two text sections", concat(
			section(kindText, 0x01A00000, 4, []byte{1, 2, 3, 4}),
			section(kindText, 0x01B00000, 4, []byte{1, 2, 3, 4}))},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if err := checkCode(c.data, nil); err != nil {
				t.Fatalf("checkCode: %v", err)
			}
		})
	}
}

func TestCheckCodeErrors(t *testing.T) {
	data := section(kindData, 0x01400000, 4, []byte{1, 2, 3, 4})
	reserved := section(kindData, 0x01400000, 4, []byte{1, 2, 3, 4})
	reserved[3] = 1
	cases := []struct {
		name    string
		data    []byte
		overlay map[uint8]uint32
		want    string
	}{
		{"unknown kind", section(0x05, 0x01400000, 0, nil), nil, "CODE: section 0: unknown kind 0x05"},
		{"reserved byte", concat(data, reserved), nil, "CODE: section 1: reserved fields must be 0"},
		{"outside the window", section(kindData, 0x01A00000, 4, []byte{1, 2, 3, 4}), nil,
			"CODE: section 0 (.data at 0x01A00000, 4 bytes) is outside its region 0x01400000-0x019FFFFF"},
		{"truncated", concat(data, []byte{0x02, 0, 0}), nil, "CODE: section 1 runs past the end of the chunk"},
		{"overlap", concat(data, section(kindData, 0x01400000, 4, []byte{1, 2, 3, 4})), nil,
			"CODE: section 1 overlaps section 0"},
		{"before the overlay", section(kindText, 0x01BFFFFC, 8, make([]byte, 8)), map[uint8]uint32{kindText: 0x01C00000},
			"CODE: section 0 (.text at 0x01BFFFFC) starts before its overlay start 0x01C00000"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			err := checkCode(c.data, c.overlay)
			if err == nil || !strings.Contains(err.Error(), c.want) {
				t.Fatalf("err = %v, want %q", err, c.want)
			}
		})
	}
}

func TestCheckResident(t *testing.T) {
	overlay := map[uint8]uint32{kindText: 0x01C00000}
	ok := []Section{
		{kindText, 0x01BFFFF8, 8},    // ends at the overlay start
		{kindText, 0x01C00000, 0},    // size 0
		{kindData, 0x01800000, 0x10}, // no data overlay
	}
	if err := checkResident(ok, overlay); err != nil {
		t.Fatalf("checkResident: %v", err)
	}
	bad := []Section{{kindData, 0x01400000, 4}, {kindText, 0x01BFFFFC, 8}}
	err := checkResident(bad, overlay)
	if want := "RSCV: section 1 ends past its overlay start 0x01C00000"; err == nil || err.Error() != want {
		t.Fatalf("err = %v, want %q", err, want)
	}
}

func TestOverlayStarts(t *testing.T) {
	starts, err := testOverlay().starts()
	if err != nil {
		t.Fatalf("starts: %v", err)
	}
	want := map[uint8]uint32{kindText: 0x01C00000, kindData: 0x01600000, kindRodata: 0x01300000, kindBss: 0x01100000}
	for k, v := range want {
		if starts[k] != v {
			t.Errorf("kind %d = 0x%08X, want 0x%08X", k, starts[k], v)
		}
	}
	if starts, err := (&Overlay{Data: "0x01400000"}).starts(); err != nil || len(starts) != 1 {
		t.Errorf("data only: %v %v", starts, err)
	}
	for _, c := range []struct {
		name    string
		overlay Overlay
		want    string
	}{
		{"bad hex", Overlay{Text: "0x01G00000"}, `overlay text "0x01G00000" must be a hexadecimal address "0x…"`},
		{"no prefix", Overlay{Text: "01C00000"}, `overlay text "01C00000" must be a hexadecimal address "0x…"`},
		{"unaligned", Overlay{Data: "0x01600002"}, `overlay data 0x01600002 is not 4-byte aligned`},
		{"window end", Overlay{Text: "0x02000000"}, `overlay text 0x02000000 is outside the .text window 0x01A00000-0x01FFFFFF`},
		{"below window", Overlay{Bss: "0x00FFFFFC"}, `overlay bss 0x00FFFFFC is outside the .bss window 0x01000000-0x011FFFFF`},
	} {
		t.Run(c.name, func(t *testing.T) {
			_, err := c.overlay.starts()
			if err == nil || err.Error() != c.want {
				t.Fatalf("err = %v, want %q", err, c.want)
			}
		})
	}
}

func TestLoadManifestOverlay(t *testing.T) {
	const base = `"name": "G", "regions": ["europe"], "rscv": "g.rscv"`
	m, err := loadManifest(writeManifest(t, `{`+base+`, "overlay": {"text": "0x01C00000", "bss": null}}`))
	if err != nil {
		t.Fatalf("loadManifest: %v", err)
	}
	if m.Overlay == nil || m.Overlay.Text != "0x01C00000" || m.Overlay.Bss != "" {
		t.Errorf("overlay = %+v", m.Overlay)
	}
	for _, c := range []struct{ name, json, want string }{
		{"unknown key", `{` + base + `, "overlay": {"code": "0x01C00000"}}`, `unknown field "code"`},
		{"not an object", `{` + base + `, "overlay": "0x01C00000"}`, "overlay must be an object of strings"},
		{"number value", `{` + base + `, "overlay": {"text": 29360128}}`, "overlay must be an object of strings"},
		{"unaligned", `{` + base + `, "overlay": {"text": "0x01C00001"}}`, "overlay text 0x01C00001 is not 4-byte aligned"},
		{"code slot", `{` + base + `, "assets": [{"name": "M", "type": "CODE", "file": "m.rscv", "slot": 1}]}`,
			`asset "M": CODE asset: slot, format and count must be 0`},
		{"code boot", `{` + base + `, "assets": [{"name": "M", "type": "CODE", "file": "m.rscv", "boot": true}]}`,
			`asset "M": CODE asset: boot must be false`},
	} {
		t.Run(c.name, func(t *testing.T) {
			path := writeManifest(t, c.json)
			_, err := loadManifest(path)
			if err == nil || !strings.HasPrefix(err.Error(), path+": ") || !strings.Contains(err.Error(), c.want) {
				t.Fatalf("err = %v, want %q", err, c.want)
			}
		})
	}
}

func TestPackCode(t *testing.T) {
	m := packDir(t, map[string][]byte{
		"game.rscv": testRscv(),
		"mod.rscv":  appendChunk(nil, "RSCV", testModule()),
		"tiles.bin": {1},
	})
	m.Overlay = testOverlay()
	m.Assets = []Asset{
		{Name: "TILES", Type: "TILS", File: "tiles.bin"},
		{Name: "LEVEL1", Type: "CODE", File: "mod.rscv"},
	}
	if err := m.validate(); err != nil {
		t.Fatalf("validate: %v", err)
	}
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	c := readCart(t, file)
	if e := c.indx[2]; e.typ != "CODE" || e.id != 2 || e.flags != 0 {
		t.Errorf("INDX 2 = %+v", e)
	}
	if want := append(make([]byte, assetHeadSize), testModule()...); !bytes.Equal(c.chunks[4].data, want) {
		t.Errorf("CODE data = % X\nwant 8 zero bytes, then the section list % X", c.chunks[4].data, want)
	}
	// no overlay: no resident / overlay check
	m.Overlay = nil
	if _, err := pack(m, time.Now()); err != nil {
		t.Fatalf("pack without overlay: %v", err)
	}
}

func TestPackOverlayErrors(t *testing.T) {
	for _, c := range []struct {
		name    string
		overlay *Overlay
		module  []byte
		want    string
	}{
		{"main past the overlay", &Overlay{Text: "0x01A00004"}, appendChunk(nil, "RSCV", testModule()),
			"game.rscv: RSCV: section 0 ends past its overlay start 0x01A00004"},
		{"module before the overlay", &Overlay{Data: "0x01600004"}, appendChunk(nil, "RSCV", testModule()),
			`asset "M": mod.rscv: CODE: section 1 (.data at 0x01600000) starts before its overlay start 0x01600004`},
		{"not an RSCV chunk", testOverlay(), appendChunk(nil, "MPUC", testModule()), "not a RSCV chunk"},
		{"bad section list", testOverlay(), appendChunk(nil, "RSCV", section(0x07, 0x01C00000, 0, nil)),
			`asset "M": mod.rscv: CODE: section 0: unknown kind 0x07`},
	} {
		t.Run(c.name, func(t *testing.T) {
			m := packDir(t, map[string][]byte{"game.rscv": testRscv(), "mod.rscv": c.module})
			m.Overlay = c.overlay
			m.Assets = []Asset{{Name: "M", Type: "CODE", File: "mod.rscv"}}
			_, err := pack(m, time.Now())
			if err == nil || !strings.Contains(err.Error(), c.want) {
				t.Fatalf("err = %v, want %q", err, c.want)
			}
		})
	}
}
