// n32mpu command: options, outputs, -d and its round trip
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/natoga32/n32mpu/internal/asm"
)

func cmd(args ...string) (int, string, string) {
	var o, e bytes.Buffer
	code := run(args, &o, &e)
	return code, o.String(), e.String()
}

func TestAssembleSample(t *testing.T) {
	dir := t.TempDir()
	out, inc := filepath.Join(dir, "dot.mpuc"), filepath.Join(dir, "dot.inc")
	if code, _, e := cmd("-o", out, "-inc", inc, "testdata/dot.s"); code != 0 {
		t.Fatalf("exit %d: %s", code, e)
	}
	b, _ := os.ReadFile(out)
	img, err := asm.ReadMPUC(b)
	if err != nil {
		t.Fatal(err)
	}
	if img.Words[asm.MemP][8] != 0x5100000000000000 || img.Words[asm.MemX][19] != 0x40800000 {
		t.Error("image")
	}
	text, _ := os.ReadFile(inc)
	if !strings.Contains(string(text), ".equ vec_b_DMA, 0x20000") {
		t.Errorf("inc:\n%s", text)
	}

	// -d lists it; the listing assembles back to the same payload
	code, listing, e := cmd("-d", out)
	if code != 0 {
		t.Fatalf("-d: %s", e)
	}
	for _, want := range []string{"   0  3A60000000000010  li r0, 16", "   4  5900000600000003  do 3, 6",
		".x\n        .org 16\n   16  .word 0x3F800000  ; 1065353216, 1.0", ".y\n        .org 0"} {
		if !strings.Contains(listing, want) {
			t.Errorf("missing %q in\n%s", want, listing)
		}
	}
	again := filepath.Join(dir, "again.s")
	os.WriteFile(again, []byte(asListing(listing)), 0644)
	out2 := filepath.Join(dir, "again.mpuc")
	if code, _, e := cmd("-o", out2, again); code != 0 {
		t.Fatalf("listing does not assemble: %s\n%s", e, asListing(listing))
	}
	b2, _ := os.ReadFile(out2)
	if !bytes.Equal(b, b2) {
		t.Error("round trip: payload differs")
	}
}

// asListing turns a -d listing back into source: drop the address and hex columns
func asListing(l string) string {
	var sb strings.Builder
	for _, line := range strings.Split(l, "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) >= 3 && len(f[1]) == 16: // P: addr word text
			sb.WriteString(strings.Join(f[2:], " ") + "\n")
		case len(f) >= 2 && f[1] == ".word":
			sb.WriteString(strings.Join(f[1:], " ") + "\n")
		default:
			sb.WriteString(line + "\n")
		}
	}
	return sb.String()
}

func TestUsageAndErrors(t *testing.T) {
	dir := t.TempDir()
	if code, _, e := cmd(); code != 2 || !strings.Contains(e, "usage: n32mpu") {
		t.Errorf("no argument: %d %q", code, e)
	}
	if code, _, _ := cmd("-bogus", "x.s"); code != 2 {
		t.Error("unknown flag")
	}
	if code, _, e := cmd("-f", "rscv", "testdata/dot.s"); code != 1 || !strings.Contains(e, "unknown output format") {
		t.Errorf("-f rscv: %q", e)
	}
	if code, _, e := cmd("missing.s"); code != 1 || !strings.Contains(e, "missing.s") {
		t.Errorf("missing: %q", e)
	}
	bad := filepath.Join(dir, "bad.s")
	os.WriteFile(bad, []byte("nop\nfadd f0, f1, i2\n"), 0644)
	out := filepath.Join(dir, "bad.mpuc")
	if code, _, e := cmd("-o", out, bad); code != 1 || !strings.Contains(e, "bad.s:2:") {
		t.Errorf("bad: %q", e)
	}
	if _, err := os.Stat(out); err == nil {
		t.Error("output written on error")
	}
	// an -inc clash writes nothing either
	clash := filepath.Join(dir, "clash.s")
	os.WriteFile(clash, []byte(".global v\n.x\nv: .word 1\nv_DMA: .word 2\n"), 0644)
	if code, _, _ := cmd("-o", out, "-inc", filepath.Join(dir, "c.inc"), clash); code != 1 {
		t.Error("clash")
	}
	if _, err := os.Stat(out); err == nil {
		t.Error("output written on -inc error")
	}
}

func TestIncludeDirs(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "inc"), 0755)
	os.WriteFile(filepath.Join(dir, "inc", "k.inc"), []byte(".equ K, 9\n"), 0644)
	src := filepath.Join(dir, "s.s")
	os.WriteFile(src, []byte(".include \"k.inc\"\nrep K\nnop\n"), 0644)
	out := filepath.Join(dir, "s.mpuc")
	if code, _, _ := cmd("-o", out, src); code != 1 {
		t.Error("include found without -I")
	}
	if code, _, e := cmd("-o", out, "-I", filepath.Join(dir, "inc"), src); code != 0 {
		t.Errorf("-I: %s", e)
	}
}

func TestDisasmIllegalAndBadPayload(t *testing.T) {
	dir := t.TempDir()
	// one P section of one zero word: listed as illegal with its reason
	p := filepath.Join(dir, "z.mpuc")
	os.WriteFile(p, append([]byte{1, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0}, make([]byte, 8)...), 0644)
	if code, l, _ := cmd("-d", p); code != 0 || !strings.Contains(l, ".illegal") || !strings.Contains(l, "unknown opcode 0x00") {
		t.Errorf("%q", l)
	}
	bads := map[string][]byte{
		"truncated section header": {1, 0, 0},
		"section kind 0x04":        {4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		"reserved bytes":           {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
		"not whole words":          {2, 0, 0, 0, 0, 0, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0},
		"data truncated":           {3, 0, 0, 0, 0, 0, 2, 0, 8, 0, 0, 0, 1, 2},
		"in two sections": {2, 0, 0, 0, 0, 0, 1, 0, 4, 0, 0, 0, 1, 0, 0, 0,
			2, 0, 0, 0, 0, 0, 1, 0, 4, 0, 0, 0, 1, 0, 0, 0},
	}
	for want, b := range bads {
		os.WriteFile(p, b, 0644)
		if code, _, e := cmd("-d", p); code != 1 || !strings.Contains(e, want) {
			t.Errorf("%s: %d %q", want, code, e)
		}
	}
	// P past its 32 KiB: refused
	os.WriteFile(p, []byte{1, 0, 0, 0, 0xF8, 0x7F, 0, 0, 16, 0, 0, 0}, 0644)
	if code, _, e := cmd("-d", p); code != 1 || !strings.Contains(e, "not whole words inside") {
		t.Errorf("P past end: %q", e)
	}
}
