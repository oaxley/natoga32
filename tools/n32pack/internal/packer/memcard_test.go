// Tests of the game ID and the MCRD chunk (13 3.14)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package packer

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

func TestPackGameID(t *testing.T) {
	m := packDir(t, map[string][]byte{"game.rscv": testRscv()})
	m.GameID = "0x0123456789abCDEF"
	if err := m.validate(); err != nil {
		t.Fatalf("validate: %v", err)
	}
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	c := readCart(t, file)
	if got := binary.LittleEndian.Uint64(c.ihdr[0x38:]); got != 0x0123456789ABCDEF {
		t.Errorf("IHDR game ID 0x%016X", got)
	}
	if len(c.indx) != 1 {
		t.Errorf("INDX %v: no MCRD expected", c.indx)
	}
}

func TestPackNoGameID(t *testing.T) {
	m := packDir(t, map[string][]byte{"game.rscv": testRscv()})
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	c := readCart(t, file)
	if got := binary.LittleEndian.Uint64(c.ihdr[0x38:]); got != 0 {
		t.Errorf("IHDR game ID 0x%016X, want 0", got)
	}
}

func TestPackMcrd(t *testing.T) {
	m := layoutManifest(t)
	m.GameID = "0x1111111111111111"
	m.MemcardRead = []string{"0x0123456789ABCDEF", "0xfedcba9876543210"}
	if err := m.validate(); err != nil {
		t.Fatalf("validate: %v", err)
	}
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	c := readCart(t, file)
	// RSCV, TILS, TPAL, MCRD, dSYM
	if len(c.indx) != 5 || c.indx[3].typ != "MCRD" || c.indx[4].typ != "dSYM" {
		t.Fatalf("INDX %v", c.indx)
	}
	e := c.indx[3]
	if e.id != 3 || e.flags != 0 || e.length != 16 {
		t.Errorf("MCRD entry %+v", e)
	}
	mcrd := c.chunks[5] // IHDR, INDX, RSCV, TILS, TPAL, MCRD
	if mcrd.typ != "MCRD" || mcrd.offset != e.offset {
		t.Fatalf("chunk %s at %d, entry at %d", mcrd.typ, mcrd.offset, e.offset)
	}
	want := []byte{0xEF, 0xCD, 0xAB, 0x89, 0x67, 0x45, 0x23, 0x01, 0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE}
	if !bytes.Equal(mcrd.data, want) {
		t.Errorf("MCRD data % X", mcrd.data)
	}
}

func TestPackMcrdEmpty(t *testing.T) {
	m := packDir(t, map[string][]byte{"game.rscv": testRscv()})
	m.GameID = "0x1111111111111111"
	m.MemcardRead = []string{}
	if err := m.validate(); err != nil {
		t.Fatalf("validate: %v", err)
	}
	file, err := pack(m, time.Now())
	if err != nil {
		t.Fatalf("pack: %v", err)
	}
	if c := readCart(t, file); len(c.indx) != 1 {
		t.Errorf("INDX %v: no MCRD expected", c.indx)
	}
}

func TestManifestGameIDErrors(t *testing.T) {
	const base = `"name": "G", "regions": ["europe"], "rscv": "g.rscv"`
	ids := func(n int) string {
		list := make([]string, n)
		for i := range list {
			list[i] = `"0x00000000000001` + string("0123456789ABCDEF"[i/16]) + string("0123456789ABCDEF"[i%16]) + `"`
		}
		return "[" + strings.Join(list, ", ") + "]"
	}
	for _, tc := range []struct {
		name, json, want string
	}{
		{"short game_id", `{` + base + `, "game_id": "0x12"}`, "game_id must be 0x and 16 hex digits"},
		{"zero game_id", `{` + base + `, "game_id": "0x0000000000000000"}`, "game_id must not be 0"},
		{"game_id without 0x", `{` + base + `, "game_id": "0123456789ABCDEF"}`, "game_id must be 0x and 16 hex digits"},
		{"game_id 17 digits", `{` + base + `, "game_id": "0x0123456789ABCDEF0"}`, "game_id must be 0x and 16 hex digits"},
		{"game_id bad digit", `{` + base + `, "game_id": "0x0123456789ABCDEG"}`, "game_id must be 0x and 16 hex digits"},
		{"empty game_id", `{` + base + `, "game_id": ""}`, "game_id must be 0x and 16 hex digits"},
		{"game_id not a string", `{` + base + `, "game_id": 12}`, "game_id must be a string"},
		{"memcard_read not a list", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": "0x2222222222222222"}`, "memcard_read must be a list of strings"},
		{"memcard_read without game_id", `{` + base + `, "memcard_read": ["0x2222222222222222"]}`, "memcard_read needs a game_id"},
		{"memcard_read zero", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ["0x0000000000000000"]}`, "memcard_read[0] must not be 0"},
		{"memcard_read bad", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ["0x22"]}`, "memcard_read[0] must be 0x and 16 hex digits"},
		{"memcard_read duplicate", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ["0x2222222222222222", "0x2222222222222222"]}`, "memcard_read[1]: duplicate game ID 0x2222222222222222"},
		{"memcard_read duplicate case", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ["0xAAAAAAAAAAAAAAAA", "0xaaaaaaaaaaaaaaaa"]}`, "memcard_read[1]: duplicate game ID 0xAAAAAAAAAAAAAAAA"},
		{"memcard_read own ID", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ["0x1111111111111111"]}`, "memcard_read[0] is the game's own ID"},
		{"memcard_read 17", `{` + base + `, "game_id": "0x1111111111111111", "memcard_read": ` + ids(17) + `}`, "memcard_read: at most 16 game IDs"},
	} {
		t.Run(tc.name, func(t *testing.T) {
			path := writeManifest(t, tc.json)
			_, err := loadManifest(path)
			if err == nil {
				t.Fatal("no error")
			}
			if !strings.HasPrefix(err.Error(), path+": ") || !strings.Contains(err.Error(), tc.want) {
				t.Errorf("error = %q, want %q prefixed with the path", err, tc.want)
			}
		})
	}
	// absent or null game_id: no ID
	for _, json := range []string{`{` + base + `}`, `{` + base + `, "game_id": null}`} {
		m, err := loadManifest(writeManifest(t, json))
		if err != nil {
			t.Errorf("%s: %v", json, err)
		} else if m.GameID != "" {
			t.Errorf("%s: game_id %q", json, m.GameID)
		}
	}
	// 16 IDs are accepted
	path := writeManifest(t, `{`+base+`, "game_id": "0x1111111111111111", "memcard_read": `+ids(16)+`}`)
	if _, err := loadManifest(path); err != nil {
		t.Errorf("16 IDs: %v", err)
	}
}

func TestRunNoGameIDWarning(t *testing.T) {
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, "game.rscv"), testRscv(), 0o644); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(dir, "game.json")
	if err := os.WriteFile(path, []byte(`{"name": "X", "regions": ["europe"], "rscv": "game.rscv"}`), 0o644); err != nil {
		t.Fatal(err)
	}
	out := filepath.Join(dir, "game.n32")
	var stdout, stderr bytes.Buffer
	if code := Run([]string{"-o", out, path}, &stdout, &stderr); code != 0 {
		t.Fatalf("exit %d: %s", code, stderr.String())
	}
	lines := strings.Split(strings.TrimSuffix(stderr.String(), "\n"), "\n")
	if len(lines) != 1 || !strings.Contains(lines[0], "no game_id") || !strings.HasPrefix(lines[0], "n32pack: ") {
		t.Errorf("stderr %q", stderr.String())
	}
	if _, err := os.Stat(out); err != nil {
		t.Errorf("no cartridge: %v", err)
	}
}

func TestRunNewGameID(t *testing.T) {
	re := regexp.MustCompile(`^0x[0-9A-F]{16}\n$`)
	seen := map[string]bool{}
	for i := 0; i < 8; i++ {
		var stdout, stderr bytes.Buffer
		if code := Run([]string{"--new-game-id"}, &stdout, &stderr); code != 0 {
			t.Fatalf("exit %d: %s", code, stderr.String())
		}
		got := stdout.String()
		if !re.MatchString(got) || got == "0x0000000000000000\n" {
			t.Errorf("stdout %q", got)
		}
		if stderr.Len() != 0 {
			t.Errorf("stderr %q", stderr.String())
		}
		seen[got] = true
	}
	if len(seen) < 2 {
		t.Errorf("8 runs gave %d distinct IDs", len(seen))
	}
}

func TestRunNewGameIDUsage(t *testing.T) {
	manifest := runDir(t, nil)
	for _, args := range [][]string{
		{"--new-game-id", manifest},
		{"--new-game-id", "-o", "x.n32"},
	} {
		var stdout, stderr bytes.Buffer
		if code := Run(args, &stdout, &stderr); code != 2 {
			t.Errorf("%q: exit %d, want 2", args, code)
		}
		if stdout.Len() != 0 {
			t.Errorf("%q: stdout %q", args, stdout.String())
		}
	}
}
