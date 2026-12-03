package assembler

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// writeFiles writes name -> content under dir, creating subdirectories
func writeFiles(t *testing.T, dir string, files map[string]string) {
	t.Helper()
	for name, content := range files {
		path := filepath.Join(dir, name)
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(content), 0o644); err != nil {
			t.Fatal(err)
		}
	}
}

// assembleRom assembles dir/main.s as a ROM with extra arguments; returns the
// image, the tool output and the error
func assembleRom(t *testing.T, n32asm, dir string, extra ...string) ([]byte, string, error) {
	t.Helper()
	output := filepath.Join(dir, "out.rom")
	args := append([]string{filepath.Join(dir, "main.s"), "-f", "rom", "-o", output}, extra...)
	out, err := exec.Command(n32asm, args...).CombinedOutput()
	if err != nil {
		return nil, string(out), err
	}
	data, rerr := os.ReadFile(output)
	if rerr != nil {
		t.Fatal(rerr)
	}
	return data, string(out), nil
}

// .include (14 3.15): relative to the including file first, then each -I
// directory in order; a loop or a missing file is an error that names the file
func TestIncludeSearchPath(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	t.Run("nested include is relative to the including file", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":    ".rom\n.include \"lib/a.inc\"\n.word VAL\n",
			"lib/a.inc": ".include \"b.inc\"\n",
			"lib/b.inc": ".equ VAL, 0x11223344\n",
			"b.inc":     ".equ VAL, 0x55555555\n", // next to main.s: must not be picked
		})
		data, out, err := assembleRom(t, n32asm, dir)
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if want := []byte{0x44, 0x33, 0x22, 0x11}; !bytes.Equal(data, want) {
			t.Errorf("image = % x, want % x", data, want)
		}
	})

	t.Run("-I directories are searched in order, after the including file", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":        ".rom\n.include \"hw.inc\"\n.include \"local.inc\"\n.word A\n.word B\n",
			"one/hw.inc":    ".equ A, 1\n",
			"two/hw.inc":    ".equ A, 2\n",
			"local.inc":     ".equ B, 3\n",
			"one/local.inc": ".equ B, 4\n",
		})
		data, out, err := assembleRom(t, n32asm, dir, "-I", filepath.Join(dir, "one"), "-I", filepath.Join(dir, "two"))
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if want := []byte{1, 0, 0, 0, 3, 0, 0, 0}; !bytes.Equal(data, want) {
			t.Errorf("image = % x, want % x", data, want)
		}

		data, out, err = assembleRom(t, n32asm, dir, "-I", filepath.Join(dir, "two"), "-I", filepath.Join(dir, "one"))
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if data[0] != 2 {
			t.Errorf("A = %d with -I two -I one, want 2", data[0])
		}
	})

	t.Run("a file found through -I includes relative to itself", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":       ".rom\n.include \"sdk.inc\"\n.word X\n",
			"sdk/sdk.inc":  ".include \"part.inc\"\n",
			"sdk/part.inc": ".equ X, 7\n",
		})
		data, out, err := assembleRom(t, n32asm, dir, "-I", filepath.Join(dir, "sdk"))
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if data[0] != 7 {
			t.Errorf("X = %d, want 7", data[0])
		}
	})

	t.Run("an include loop through two files is an error", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":    ".rom\n.include \"a.inc\"\n",
			"a.inc":     ".include \"sub/b.inc\"\n",
			"sub/b.inc": ".include \"../a.inc\"\n",
		})
		_, out, err := assembleRom(t, n32asm, dir)
		if err == nil {
			t.Fatal("assembly succeeded, want an include loop error")
		}
		if !strings.Contains(out, "includes itself") || !strings.Contains(out, "b.inc:1") {
			t.Errorf("error does not name the loop in b.inc:\n%s", out)
		}
	})

	t.Run("a missing file is an error naming the including file and line", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s": ".rom\n.include \"a.inc\"\n",
			"a.inc":  "; comment\n.include \"nowhere.inc\"\n",
		})
		_, out, err := assembleRom(t, n32asm, dir, "-I", filepath.Join(dir, "inc"))
		if err == nil {
			t.Fatal("assembly succeeded, want a missing file error")
		}
		if !strings.Contains(out, "a.inc:2") || !strings.Contains(out, "nowhere.inc") || !strings.Contains(out, "not found") {
			t.Errorf("error does not name a.inc:2 and the file:\n%s", out)
		}
	})

	t.Run("an error inside an included file names that file", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":  ".rom\nnop\n.include \"bad.inc\"\n",
			"bad.inc": "nop\nnop\nfrobnicate x1\n",
		})
		_, out, err := assembleRom(t, n32asm, dir)
		if err == nil {
			t.Fatal("assembly succeeded, want an error")
		}
		if !strings.Contains(out, "bad.inc:3") {
			t.Errorf("error does not name bad.inc:3:\n%s", out)
		}
	})

	t.Run("the same file included twice (no loop) is allowed", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s": ".rom\n.include \"w.inc\"\n.include \"w.inc\"\n",
			"w.inc":  ".word 9\n",
		})
		data, out, err := assembleRom(t, n32asm, dir)
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if want := []byte{9, 0, 0, 0, 9, 0, 0, 0}; !bytes.Equal(data, want) {
			t.Errorf("image = % x, want % x", data, want)
		}
	})
}

// .incbin: relative to the file that holds it, then each -B directory in order;
// a missing file names the searched places
func TestIncbinSearchPath(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	t.Run("relative to the including file", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":       ".rom\n.include \"lib/a.inc\"\n",
			"lib/a.inc":    ".incbin \"data.bin\"\n",
			"lib/data.bin": "\x01\x02\x03\x04",
			"data.bin":     "\x09\x09\x09\x09", // next to main.s: must not be picked
		})
		data, out, err := assembleRom(t, n32asm, dir)
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if want := []byte{1, 2, 3, 4}; !bytes.Equal(data, want) {
			t.Errorf("image = % x, want % x", data, want)
		}
	})

	t.Run("-B directories are searched in order, after the including file", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":    ".rom\n.incbin \"a.bin\"\n.incbin \"b.bin\"\n",
			"one/a.bin": "\x01\x00\x00\x00",
			"two/a.bin": "\x02\x00\x00\x00",
			"b.bin":     "\x03\x00\x00\x00",
			"one/b.bin": "\x04\x00\x00\x00",
		})
		data, out, err := assembleRom(t, n32asm, dir, "-B", filepath.Join(dir, "one"), "-B", filepath.Join(dir, "two"))
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if want := []byte{1, 0, 0, 0, 3, 0, 0, 0}; !bytes.Equal(data, want) {
			t.Errorf("image = % x, want % x", data, want)
		}
		data, out, err = assembleRom(t, n32asm, dir, "-B", filepath.Join(dir, "two"), "-B", filepath.Join(dir, "one"))
		if err != nil {
			t.Fatalf("assembly failed: %v\n%s", err, out)
		}
		if data[0] != 2 {
			t.Errorf("a.bin = %d with -B two -B one, want 2", data[0])
		}
	})

	t.Run("-I does not apply to .incbin, -B does not apply to .include", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s":    ".rom\n.incbin \"x.bin\"\n",
			"inc/x.bin": "\x01\x00\x00\x00",
		})
		if _, out, err := assembleRom(t, n32asm, dir, "-I", filepath.Join(dir, "inc")); err == nil {
			t.Errorf("-I found an .incbin file:\n%s", out)
		}
		writeFiles(t, dir, map[string]string{
			"main.s":    ".rom\n.include \"x.inc\"\n",
			"bin/x.inc": ".word 1\n",
		})
		if _, out, err := assembleRom(t, n32asm, dir, "-B", filepath.Join(dir, "bin")); err == nil {
			t.Errorf("-B found an .include file:\n%s", out)
		}
	})

	t.Run("a missing file is an error naming the file, line and searched places", func(t *testing.T) {
		dir := t.TempDir()
		writeFiles(t, dir, map[string]string{
			"main.s": ".rom\n.include \"a.inc\"\n",
			"a.inc":  "nop\n.incbin \"nowhere.bin\"\n",
		})
		_, out, err := assembleRom(t, n32asm, dir, "-B", filepath.Join(dir, "assets"))
		if err == nil {
			t.Fatal("assembly succeeded, want a missing file error")
		}
		if !strings.Contains(out, "a.inc:2") || !strings.Contains(out, "file not found") || !strings.Contains(out, "assets") {
			t.Errorf("error does not name a.inc:2 and the searched places:\n%s", out)
		}
	})
}
