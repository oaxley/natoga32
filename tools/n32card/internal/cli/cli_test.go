// Tests of the n32card command line
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package cli

import (
	"bytes"
	"encoding/binary"
	"hash/crc32"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/natoga32/n32card/internal/card"
)

const gameID = "0x0123456789abcdef"

func run(t *testing.T, args ...string) (int, string, string) {
	t.Helper()
	var out, errOut bytes.Buffer
	code := Run(args, &out, &errOut)
	return code, out.String(), errOut.String()
}

func mustRun(t *testing.T, args ...string) string {
	t.Helper()
	code, out, errOut := run(t, args...)
	if code != 0 {
		t.Fatalf("%v: exit %d: %s", args, code, errOut)
	}
	return out
}

func formatted(t *testing.T) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), "card.n32m")
	mustRun(t, "format", path, "--size", "16", "--serial", "00000", "--date", "0", "--label", "test")
	return path
}

func read(t *testing.T, path string) []byte {
	t.Helper()
	b, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

func TestFormat(t *testing.T) {
	dir := t.TempDir()
	for _, size := range []string{"16", "32"} {
		path := filepath.Join(dir, size+".n32m")
		mustRun(t, "format", path, "--size", size, "--serial", "Ab012", "--date", "0")
		img := read(t, path)
		want, _ := card.Format(map[string]int{"16": 16, "32": 32}[size], mustSerial(t, "Ab012"), "", 0)
		if !bytes.Equal(img, want.Image) {
			t.Errorf("size %s: image differs from card.Format", size)
		}
	}
	// random serial, default date
	path := filepath.Join(dir, "r.n32m")
	mustRun(t, "format", path, "--size", "16")
	if c, err := card.Open(read(t, path)); err != nil || len(c.Image) != 16<<20 {
		t.Errorf("random serial card: %v", err)
	}
	for _, bad := range [][]string{
		{"format", path, "--size", "8"},
		{"format", path, "--size", "16", "--serial", "AB-12"},
		{"format", path, "--size", "16", "--label", strings.Repeat("x", 33)},
	} {
		if code, _, _ := run(t, bad...); code != 1 {
			t.Errorf("%v: exit %d, want 1", bad, code)
		}
	}
	if code, _, _ := run(t, "format", path); code != 2 {
		t.Errorf("format without --size: exit %d, want 2", code)
	}
}

func mustSerial(t *testing.T, s string) uint32 {
	v, err := card.PackSerial(s)
	if err != nil {
		t.Fatal(err)
	}
	return v
}

func TestImportListExportRemove(t *testing.T) {
	path := formatted(t)
	dir := filepath.Dir(path)
	in := filepath.Join(dir, "in.bin")
	data := bytes.Repeat([]byte("natoga32"), 1000)
	if err := os.WriteFile(in, data, 0o644); err != nil {
		t.Fatal(err)
	}
	mustRun(t, "import", path, gameID, "slot 1", "save", in)
	mustRun(t, "import", path, gameID, "opts", "0x80", in)
	mustRun(t, "import", path, gameID, "cfg", "3", in)

	out := mustRun(t, "ls", path)
	for _, want := range []string{"0x0123456789abcdef", "slot 1", "save", "8000", "opts", "0x80", "settings", "00000", "test"} {
		if !strings.Contains(out, want) {
			t.Errorf("ls output lacks %q:\n%s", want, out)
		}
	}

	outFile := filepath.Join(dir, "out.bin")
	mustRun(t, "export", path, gameID, "slot 1", outFile)
	if !bytes.Equal(read(t, outFile), data) {
		t.Error("exported bytes differ")
	}

	mustRun(t, "rm", path, gameID, "slot 1")
	if out := mustRun(t, "ls", path); strings.Contains(out, "slot 1") {
		t.Errorf("file still listed after rm:\n%s", out)
	}
	if code, _, _ := run(t, "export", path, gameID, "slot 1", outFile); code != 1 {
		t.Errorf("export of a removed file: exit %d", code)
	}
	if code, _, _ := run(t, "rm", path, gameID, "slot 1"); code != 1 {
		t.Errorf("rm of a removed file: exit %d", code)
	}

	// bad arguments
	before := read(t, path)
	for _, bad := range [][]string{
		{"import", path, gameID, "x", "0", in},
		{"import", path, gameID, "x", "5", in},
		{"import", path, gameID, "x", "bogus", in},
		{"import", path, "123", "x", "save", in},
		{"import", path, gameID, strings.Repeat("n", 33), "save", in},
	} {
		if code, _, _ := run(t, bad...); code == 0 {
			t.Errorf("%v accepted", bad)
		}
	}
	if !bytes.Equal(before, read(t, path)) {
		t.Error("refused commands changed the card")
	}
}

func TestCheck(t *testing.T) {
	path := formatted(t)
	in := filepath.Join(filepath.Dir(path), "in.bin")
	os.WriteFile(in, []byte("hello"), 0o644)
	mustRun(t, "import", path, gameID, "a", "user", in)
	if code, out, _ := run(t, "check", path); code != 0 {
		t.Fatalf("clean card: exit %d\n%s", code, out)
	}

	// dirty flag and an orphan block
	img := read(t, path)
	binary.LittleEndian.PutUint16(img[6:], 1)
	binary.LittleEndian.PutUint32(img[0x7C:], crc32.ChecksumIEEE(img[:0x7C]))
	binary.LittleEndian.PutUint16(img[card.BlockSize+2*100:], 0xFFFF)
	os.WriteFile(path, img, 0o644)

	code, out, _ := run(t, "check", path)
	if code != 1 || !strings.Contains(out, "orphan") || !strings.Contains(out, "dirty") {
		t.Errorf("broken card: exit %d\n%s", code, out)
	}
	if !bytes.Equal(img, read(t, path)) {
		t.Error("check without --fix changed the file")
	}
	if code, out, _ := run(t, "check", path, "--fix"); code != 0 {
		t.Errorf("check --fix: exit %d\n%s", code, out)
	}
	if code, out, _ := run(t, "check", path); code != 0 {
		t.Errorf("check after fix: exit %d\n%s", code, out)
	}
	if out := mustRun(t, "ls", path); !strings.Contains(out, " a") {
		t.Errorf("file lost by the fix:\n%s", out)
	}
}

func TestTruncatedFile(t *testing.T) {
	path := formatted(t)
	img := read(t, path)
	short := img[:len(img)-1]
	os.WriteFile(path, short, 0o644)
	for _, args := range [][]string{{"check", path}, {"check", path, "--fix"}, {"ls", path}, {"rm", path, gameID, "a"}} {
		if code, _, _ := run(t, args...); code != 1 {
			t.Errorf("%v on a truncated file: exit %d", args, code)
		}
	}
	if !bytes.Equal(short, read(t, path)) {
		t.Error("truncated file changed")
	}
	if code, _, _ := run(t, "check", filepath.Join(t.TempDir(), "missing")); code != 1 {
		t.Error("missing file: want exit 1")
	}
}

func TestUsage(t *testing.T) {
	for _, args := range [][]string{{}, {"frobnicate"}, {"ls"}, {"rm", "x"}, {"check", "x", "--bogus"}} {
		if code, _, _ := run(t, args...); code != 2 {
			t.Errorf("%v: exit %d, want 2", args, code)
		}
	}
}

func TestSmallGameIDRoundTrip(t *testing.T) {
	path := formatted(t)
	dir := filepath.Dir(path)
	in := filepath.Join(dir, "in.bin")
	if err := os.WriteFile(in, []byte("small id"), 0o644); err != nil {
		t.Fatal(err)
	}
	mustRun(t, "import", path, "0x0000000000000001", "f", "save", in)
	out := mustRun(t, "ls", path)
	var id string
	for _, line := range strings.Split(out, "\n") {
		if strings.HasSuffix(line, " f") {
			id = strings.Fields(line)[0]
		}
	}
	if id != "0x0000000000000001" {
		t.Fatalf("ls prints game ID %q, want 0x0000000000000001:\n%s", id, out)
	}
	outFile := filepath.Join(dir, "out.bin")
	mustRun(t, "export", path, id, "f", outFile)
	if string(read(t, outFile)) != "small id" {
		t.Error("exported bytes differ")
	}
	mustRun(t, "rm", path, id, "f")
	if code, _, errOut := run(t, "rm", path, id, "f"); code != 1 || !strings.Contains(errOut, "0x0000000000000001") {
		t.Errorf("rm of a missing file: exit %d, message %q", code, errOut)
	}
}
