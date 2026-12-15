// Tests of the NATOGA32 memory card format
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package card

import (
	"bytes"
	"encoding/binary"
	"errors"
	"hash/crc32"
	"strings"
	"testing"
)

const testGame = uint64(0x0123456789ABCDEF)

func le16(b []byte, off int) uint16 { return binary.LittleEndian.Uint16(b[off:]) }
func le32(b []byte, off int) uint32 { return binary.LittleEndian.Uint32(b[off:]) }

func mustFormat(t *testing.T, size int) *Card {
	t.Helper()
	c, err := Format(size, 0, "test", 0)
	if err != nil {
		t.Fatalf("Format(%d): %v", size, err)
	}
	return c
}

func pattern(n int, seed byte) []byte {
	b := make([]byte, n)
	for i := range b {
		b[i] = byte(i*7) + seed + 1
	}
	return b
}

// freeBlocks counts the data blocks marked free in the FAT
func freeBlocks(c *Card) int {
	l := c.layout()
	n := 0
	for b := int(l.DataStart); b < int(l.Blocks); b++ {
		if c.fat(uint16(b)) == fatFree {
			n++
		}
	}
	return n
}

func TestFormatLayout(t *testing.T) {
	want := []struct {
		mib                                    int
		typ                                    uint8
		blocks, fatBlocks, dirStart, dataStart uint16
	}{
		{16, 0, 4096, 2, 3, 19},
		{32, 1, 8192, 4, 5, 21},
		{64, 2, 16384, 8, 9, 25},
		{128, 3, 32768, 16, 17, 33},
	}
	for _, w := range want {
		c, err := Format(w.mib, 0x12345678&serialMask, "Label é", 1234)
		if err != nil {
			t.Fatalf("Format(%d): %v", w.mib, err)
		}
		img := c.Image
		if len(img) != w.mib<<20 {
			t.Fatalf("%d MiB: image size %d", w.mib, len(img))
		}
		if string(img[0:4]) != "N32M" || img[4] != 0x10 || img[5] != w.typ || le16(img, 6) != 0 {
			t.Errorf("%d MiB: magic/version/type/flags % x", w.mib, img[0:8])
		}
		if le32(img, 8) != 0x12345678&serialMask {
			t.Errorf("%d MiB: serial %#x", w.mib, le32(img, 8))
		}
		if le16(img, 0x0C) != w.blocks || le16(img, 0x0E) != w.blocks-w.dataStart ||
			le16(img, 0x10) != 1 || le16(img, 0x12) != w.fatBlocks ||
			le16(img, 0x14) != w.dirStart || le16(img, 0x16) != 16 ||
			le16(img, 0x18) != w.dataStart || le16(img, 0x1A) != 0 {
			t.Errorf("%d MiB: layout fields % x", w.mib, img[0x0C:0x1C])
		}
		if w.dirStart+16 != w.dataStart || 1+w.fatBlocks != w.dirStart {
			t.Fatalf("bad test table")
		}
		if le32(img, 0x1C) != 1 || le32(img, 0x20) != 1234 {
			t.Errorf("%d MiB: next seq %d date %d", w.mib, le32(img, 0x1C), le32(img, 0x20))
		}
		label := make([]byte, 32)
		copy(label, "Label é")
		if !bytes.Equal(img[0x24:0x44], label) {
			t.Errorf("%d MiB: label % x", w.mib, img[0x24:0x44])
		}
		if !bytes.Equal(img[0x44:0x7C], make([]byte, 56)) {
			t.Errorf("%d MiB: reserved not 0", w.mib)
		}
		if le32(img, 0x7C) != crc32.ChecksumIEEE(img[0:0x7C]) {
			t.Errorf("%d MiB: header CRC", w.mib)
		}
		if !bytes.Equal(img[0x80:BlockSize], make([]byte, BlockSize-0x80)) {
			t.Errorf("%d MiB: rest of block 0 not 0", w.mib)
		}
		for b := 0; b < int(w.blocks); b++ {
			v := le16(img, BlockSize+2*b)
			if b < int(w.dataStart) && v != 0xFFFE || b >= int(w.dataStart) && v != 0 {
				t.Fatalf("%d MiB: FAT[%d] = %#x", w.mib, b, v)
			}
		}
		// the FAT fills its blocks exactly
		if int(w.blocks)*2 != int(w.fatBlocks)*BlockSize {
			t.Errorf("%d MiB: FAT size", w.mib)
		}
		dir := img[int(w.dirStart)*BlockSize : int(w.dataStart)*BlockSize]
		if !bytes.Equal(dir, make([]byte, len(dir))) {
			t.Errorf("%d MiB: directory not 0", w.mib)
		}
		if _, err := Open(img); err != nil {
			t.Errorf("%d MiB: Open: %v", w.mib, err)
		}
	}
}

func TestSerialPacking(t *testing.T) {
	if v, err := PackSerial("00000"); err != nil || v != 0 {
		t.Errorf("00000: %#x %v", v, err)
	}
	if v, err := PackSerial("zzzzz"); err != nil || v != 61<<24|61<<18|61<<12|61<<6|61 {
		t.Errorf("zzzzz: %#x %v", v, err)
	}
	if v, err := PackSerial("A0000"); err != nil || v != 10<<24 {
		t.Errorf("A0000: %#x %v", v, err)
	}
	for _, bad := range []string{"A", "", "AB-12", "ABCDEF", "ABCé"} {
		if _, err := PackSerial(bad); err == nil {
			t.Errorf("PackSerial(%q) accepted", bad)
		}
	}
	for _, s := range []string{"00000", "zzzzz", "Az09b", "N32Mx"} {
		v, err := PackSerial(s)
		if err != nil || UnpackSerial(v) != s {
			t.Errorf("round trip %q: %#x %q %v", s, v, UnpackSerial(v), err)
		}
	}
}

func TestFormatRefusesBadArgs(t *testing.T) {
	if _, err := Format(8, 0, "", 0); err == nil {
		t.Error("size 8 accepted")
	}
	if _, err := Format(16, 0, strings.Repeat("x", 33), 0); err == nil {
		t.Error("label of 33 bytes accepted")
	}
	if _, err := Format(16, 0, strings.Repeat("x", 32), 0); err != nil {
		t.Errorf("label of 32 bytes refused: %v", err)
	}
	if _, err := Format(16, 1<<30, "", 0); err == nil {
		t.Error("serial with bit 30 accepted")
	}
	if _, err := Format(16, 62, "", 0); err == nil {
		t.Error("serial digit 62 accepted")
	}
}

func TestOpenRefusesBadSize(t *testing.T) {
	c := mustFormat(t, 16)
	if _, err := Open(c.Image[:len(c.Image)-1]); !errors.Is(err, ErrFormat) {
		t.Errorf("16 MiB - 1: %v", err)
	}
	bad := append([]byte(nil), c.Image...)
	bad[0x7C] ^= 1
	if _, err := Open(bad); !errors.Is(err, ErrFormat) {
		t.Errorf("bad CRC: %v", err)
	}
}

// findEntry returns the valid entry of a key
func findEntry(t *testing.T, c *Card, game uint64, name string) Entry {
	t.Helper()
	for _, e := range c.List() {
		if e.GameID == game && e.Name == name {
			return e
		}
	}
	t.Fatalf("no entry %q", name)
	return Entry{}
}

func TestImportExportRoundTrip(t *testing.T) {
	for _, size := range []int{0, 1, 4095, 4096, 4097, 100000} {
		c := mustFormat(t, 16)
		free0 := freeBlocks(c)
		data := pattern(size, 3)
		if err := c.Import(testGame, "save1", TypeSave, data, nil); err != nil {
			t.Fatalf("size %d: Import: %v", size, err)
		}
		got, err := c.Export(testGame, "save1")
		if err != nil || !bytes.Equal(got, data) {
			t.Fatalf("size %d: Export: %v (len %d)", size, err, len(got))
		}
		nblk := (size + BlockSize - 1) / BlockSize
		if free0-freeBlocks(c) != nblk {
			t.Errorf("size %d: %d blocks used, want %d", size, free0-freeBlocks(c), nblk)
		}
		if int(le16(c.Image, 0x0E)) != freeBlocks(c) {
			t.Errorf("size %d: header free count %d", size, le16(c.Image, 0x0E))
		}
		e := findEntry(t, c, testGame, "save1")
		wantCRC := uint32(0)
		if size > 0 {
			wantCRC = crc32.ChecksumIEEE(data)
		}
		if e.CRC != wantCRC || e.Size != uint32(size) || e.Type != TypeSave || e.Seq != 1 {
			t.Errorf("size %d: entry %+v", size, e)
		}
		if size == 0 && e.First != 0 {
			t.Errorf("empty file first block %d", e.First)
		}
		// tail of the last block is 0
		if size%BlockSize != 0 {
			b := e.First
			for c.fat(b) != fatEnd {
				b = c.fat(b)
			}
			tail := c.Image[int(b)*BlockSize+size%BlockSize : (int(b)+1)*BlockSize]
			if !bytes.Equal(tail, make([]byte, len(tail))) {
				t.Errorf("size %d: tail not 0", size)
			}
		}
		if le16(c.Image, 6)&1 != 0 {
			t.Errorf("size %d: dirty flag left set", size)
		}

		// replace: new sequence, old blocks freed
		data2 := pattern(size/2+1, 9)
		if err := c.Import(testGame, "save1", TypeSave, data2, nil); err != nil {
			t.Fatalf("size %d: replace: %v", size, err)
		}
		if got, err := c.Export(testGame, "save1"); err != nil || !bytes.Equal(got, data2) {
			t.Fatalf("size %d: Export after replace: %v", size, err)
		}
		e2 := findEntry(t, c, testGame, "save1")
		if e2.Seq != 2 || len(c.List()) != 1 || e2.Slot == e.Slot {
			t.Errorf("size %d: after replace %+v, %d entries", size, e2, len(c.List()))
		}
		nblk2 := (len(data2) + BlockSize - 1) / BlockSize
		if free0-freeBlocks(c) != nblk2 {
			t.Errorf("size %d: after replace %d blocks used, want %d", size, free0-freeBlocks(c), nblk2)
		}
		if le32(c.Image, 0x1C) != 3 {
			t.Errorf("size %d: next seq %d", size, le32(c.Image, 0x1C))
		}

		// remove frees everything
		if err := c.Remove(testGame, "save1", nil); err != nil {
			t.Fatalf("size %d: Remove: %v", size, err)
		}
		if len(c.List()) != 0 || freeBlocks(c) != free0 || int(le16(c.Image, 0x0E)) != free0 {
			t.Errorf("size %d: after remove", size)
		}
		if _, err := c.Export(testGame, "save1"); err == nil {
			t.Errorf("size %d: Export after remove succeeded", size)
		}
		if p, err := c.Check(false, nil); err != nil || len(p) != 0 {
			t.Errorf("size %d: check after remove: %v %v", size, p, err)
		}
	}
}

func TestImportRefuses(t *testing.T) {
	c := mustFormat(t, 16)
	before := append([]byte(nil), c.Image...)
	for _, name := range []string{"", strings.Repeat("n", 33), "a\x00b"} {
		if err := c.Import(testGame, name, TypeSave, []byte{1}, nil); err == nil {
			t.Errorf("name %q accepted", name)
		}
	}
	for _, typ := range []uint8{0, 5, 0x7F} {
		if err := c.Import(testGame, "x", typ, []byte{1}, nil); err == nil {
			t.Errorf("type %#x accepted", typ)
		}
	}
	// card full: one block more than the data area
	l := c.layout()
	big := make([]byte, (int(l.Blocks-l.DataStart)+1)*BlockSize)
	if err := c.Import(testGame, "big", TypeUser, big, nil); err == nil {
		t.Error("too big file accepted")
	}
	if !bytes.Equal(before, c.Image) {
		t.Error("refused imports changed the image")
	}
	// fill it, then one more byte
	if err := c.Import(testGame, "big", TypeUser, big[:len(big)-BlockSize], nil); err != nil {
		t.Fatalf("full-size import: %v", err)
	}
	before = append(before[:0], c.Image...)
	if err := c.Import(testGame, "more", 0x80, []byte{1}, nil); err == nil {
		t.Error("import on a full card accepted")
	}
	if !bytes.Equal(before, c.Image) {
		t.Error("import on a full card changed the image")
	}
}

// --- check rules -----------------------------------------------------------

// baseCard has file "A" (5000 bytes, seq 1, 2 blocks) and "B" (100 bytes, seq 2)
func baseCard(t *testing.T) *Card {
	c := mustFormat(t, 16)
	if err := c.Import(testGame, "A", TypeSave, pattern(5000, 1), nil); err != nil {
		t.Fatal(err)
	}
	if err := c.Import(testGame, "B", TypeReplay, pattern(100, 2), nil); err != nil {
		t.Fatal(err)
	}
	return c
}

// rawEntry returns the 64 bytes of a directory slot
func rawEntry(c *Card, slot int) []byte {
	off := c.entryOffset(slot)
	return c.Image[off : off+EntrySize]
}

func firstFreeData(c *Card) uint16 {
	l := c.layout()
	for b := l.DataStart; b < l.Blocks; b++ {
		if c.fat(b) == fatFree {
			return b
		}
	}
	return 0
}

func setHeader16(c *Card, off int, v uint16) {
	binary.LittleEndian.PutUint16(c.Image[off:], v)
	binary.LittleEndian.PutUint32(c.Image[0x7C:], crc32.ChecksumIEEE(c.Image[0:0x7C]))
}

func setHeader32(c *Card, off int, v uint32) {
	binary.LittleEndian.PutUint32(c.Image[off:], v)
	binary.LittleEndian.PutUint32(c.Image[0x7C:], crc32.ChecksumIEEE(c.Image[0:0x7C]))
}

func TestCheckRules(t *testing.T) {
	cases := []struct {
		name      string
		breakIt   func(c *Card, a, b Entry)
		survivors []string // files still valid after the fix
	}{
		{"being written", func(c *Card, a, b Entry) {
			copy(rawEntry(c, 10), rawEntry(c, b.Slot))
			rawEntry(c, 10)[0] = 1
			rawEntry(c, 10)[0x20] = 'C'
		}, []string{"A", "B"}},
		{"bad state", func(c *Card, a, b Entry) { rawEntry(c, b.Slot)[0] = 7 }, []string{"A"}},
		{"bad type", func(c *Card, a, b Entry) { rawEntry(c, a.Slot)[1] = 5 }, []string{"B"}},
		{"empty name", func(c *Card, a, b Entry) { rawEntry(c, a.Slot)[0x20] = 0 }, []string{"B"}},
		{"byte 0 in name", func(c *Card, a, b Entry) { copy(rawEntry(c, a.Slot)[0x20:], "A\x00x") }, []string{"B"}},
		{"block out of range", func(c *Card, a, b Entry) { c.setFAT(a.First, 0x2000) }, []string{"B"}},
		{"block in reserved range", func(c *Card, a, b Entry) { c.setFAT(a.First, 5) }, []string{"B"}},
		{"reserved FAT entry in chain", func(c *Card, a, b Entry) { c.setFAT(c.fat(a.First), 0xFFFE) }, []string{"B"}},
		{"reserved FAT entry changed", func(c *Card, a, b Entry) { c.setFAT(2, 0) }, []string{"A", "B"}},
		{"first block 0 with size", func(c *Card, a, b Entry) {
			binary.LittleEndian.PutUint16(rawEntry(c, b.Slot)[2:], 0)
		}, []string{"A"}},
		{"chain through a free entry", func(c *Card, a, b Entry) { c.setFAT(a.First, firstFreeData(c)) }, []string{"B"}},
		{"loop", func(c *Card, a, b Entry) { c.setFAT(c.fat(a.First), a.First) }, []string{"B"}},
		{"shared block", func(c *Card, a, b Entry) {
			copy(rawEntry(c, 10), rawEntry(c, b.Slot))
			rawEntry(c, 10)[0x20] = 'C'
			binary.LittleEndian.PutUint32(rawEntry(c, 10)[0x10:], 3)
			setHeader32(c, 0x1C, 4)
		}, []string{"A"}},
		{"chain too long", func(c *Card, a, b Entry) {
			binary.LittleEndian.PutUint32(rawEntry(c, a.Slot)[4:], 100)
		}, []string{"B"}},
		{"chain too short", func(c *Card, a, b Entry) {
			binary.LittleEndian.PutUint32(rawEntry(c, b.Slot)[4:], 5000)
		}, []string{"A"}},
		{"duplicate key, lower sequence", func(c *Card, a, b Entry) {
			blk := firstFreeData(c)
			c.setFAT(blk, fatEnd)
			copy(rawEntry(c, 10), rawEntry(c, b.Slot))
			binary.LittleEndian.PutUint16(rawEntry(c, 10)[2:], blk)
			binary.LittleEndian.PutUint32(rawEntry(c, 10)[0x10:], 1)
			setHeader16(c, 0x0E, uint16(freeBlocks(c)))
		}, []string{"A", "B"}},
		{"orphan block", func(c *Card, a, b Entry) { c.setFAT(firstFreeData(c), fatEnd) }, []string{"A", "B"}},
		{"wrong free count", func(c *Card, a, b Entry) { setHeader16(c, 0x0E, 7) }, []string{"A", "B"}},
		{"wrong next sequence", func(c *Card, a, b Entry) { setHeader32(c, 0x1C, 2) }, []string{"A", "B"}},
		{"dirty flag", func(c *Card, a, b Entry) { setHeader16(c, 6, 1) }, []string{"A", "B"}},
	}
	for _, tc := range cases {
		c := baseCard(t)
		a := findEntry(t, c, testGame, "A")
		b := findEntry(t, c, testGame, "B")
		tc.breakIt(c, a, b)
		before := append([]byte(nil), c.Image...)

		p, err := c.Check(false, nil)
		if err != nil || len(p) == 0 {
			t.Errorf("%s: Check(false) = %v, %v", tc.name, p, err)
		}
		if !bytes.Equal(before, c.Image) {
			t.Errorf("%s: Check(false) changed the image", tc.name)
		}
		if _, err := c.Check(true, nil); err != nil {
			t.Errorf("%s: Check(true): %v", tc.name, err)
		}
		if le16(c.Image, 6)&1 != 0 {
			t.Errorf("%s: dirty flag still set", tc.name)
		}
		if _, err := Open(c.Image); err != nil {
			t.Errorf("%s: Open after fix: %v", tc.name, err)
		}
		if p, err := c.Check(false, nil); err != nil || len(p) != 0 {
			t.Errorf("%s: second Check(false) = %v, %v", tc.name, p, err)
		}
		var names []string
		for _, e := range c.List() {
			names = append(names, e.Name)
			if _, err := c.Export(e.GameID, e.Name); err != nil {
				t.Errorf("%s: Export %q: %v", tc.name, e.Name, err)
			}
		}
		if strings.Join(names, ",") != strings.Join(tc.survivors, ",") {
			t.Errorf("%s: survivors %v, want %v", tc.name, names, tc.survivors)
		}
	}
}

func TestCheckClean(t *testing.T) {
	c := baseCard(t)
	before := append([]byte(nil), c.Image...)
	if p, err := c.Check(true, nil); err != nil || len(p) != 0 {
		t.Errorf("clean card: %v %v", p, err)
	}
	if !bytes.Equal(before, c.Image) {
		t.Error("Check(true) on a clean card changed the image")
	}
}

// --- crash prefixes -----------------------------------------------------------

type write struct {
	n    uint16
	data []byte
}

type recorder struct {
	inner  BlockWriter
	writes []write
}

func (r *recorder) WriteBlock(n uint16, data []byte) error {
	r.writes = append(r.writes, write{n, append([]byte(nil), data...)})
	return r.inner.WriteBlock(n, data)
}

// stopper forwards the first k writes, then fails
type stopper struct {
	inner BlockWriter
	left  int
}

var errStop = errors.New("stopped")

func (s *stopper) WriteBlock(n uint16, data []byte) error {
	if s.left == 0 {
		return errStop
	}
	s.left--
	return s.inner.WriteBlock(n, data)
}

func TestCrashPrefixes(t *testing.T) {
	oldData := pattern(9000, 4)
	newData := pattern(13000, 5)
	for _, replace := range []bool{false, true} {
		base := mustFormat(t, 16)
		if err := base.Import(testGame, "other", TypeSettings, pattern(300, 6), nil); err != nil {
			t.Fatal(err)
		}
		if replace {
			if err := base.Import(testGame, "f", TypeSave, oldData, nil); err != nil {
				t.Fatal(err)
			}
		}
		orig := append([]byte(nil), base.Image...)

		// count the writes
		work, _ := Open(append([]byte(nil), orig...))
		rec := &recorder{inner: work.ImageWriter()}
		if err := work.Import(testGame, "f", TypeSave, newData, rec); err != nil {
			t.Fatal(err)
		}
		n := len(rec.writes)
		if n < 4 {
			t.Fatalf("only %d writes", n)
		}
		seenNew := false
		for k := 0; k <= n; k++ {
			// the stopper path must give the same image as applying k writes
			img := append([]byte(nil), orig...)
			c, err := Open(img)
			if err != nil {
				t.Fatalf("k=%d: %v", k, err)
			}
			err = c.Import(testGame, "f", TypeSave, newData, &stopper{inner: c.ImageWriter(), left: k})
			if k < n && !errors.Is(err, errStop) || k == n && err != nil {
				t.Fatalf("k=%d: Import: %v", k, err)
			}
			ref := append([]byte(nil), orig...)
			for _, w := range rec.writes[:k] {
				copy(ref[int(w.n)*BlockSize:], w.data)
			}
			if !bytes.Equal(ref, c.Image) {
				t.Fatalf("k=%d: stopper image differs from the recorded prefix", k)
			}

			c, err = Open(c.Image)
			if err != nil {
				t.Fatalf("k=%d: Open after crash: %v", k, err)
			}
			if _, err := c.Check(true, nil); err != nil {
				t.Fatalf("k=%d: Check(true): %v", k, err)
			}
			if p, err := c.Check(false, nil); err != nil || len(p) != 0 {
				t.Fatalf("k=%d: Check(false) after fix: %v %v", k, p, err)
			}
			got, err := c.Export(testGame, "f")
			switch {
			case err == nil && bytes.Equal(got, newData):
				seenNew = true
			case seenNew:
				t.Fatalf("k=%d: new content lost after it appeared (err %v)", k, err)
			case replace && err == nil && bytes.Equal(got, oldData):
			case !replace && err != nil:
			default:
				t.Fatalf("k=%d: bad content (err %v, len %d)", k, err, len(got))
			}
			if other, err := c.Export(testGame, "other"); err != nil || !bytes.Equal(other, pattern(300, 6)) {
				t.Fatalf("k=%d: other file damaged", k)
			}
			if k == 0 && seenNew || k == n && !seenNew {
				t.Fatalf("k=%d: wrong content at the ends", k)
			}
		}
	}
}

func TestRemoveCrashPrefixes(t *testing.T) {
	base := baseCard(t)
	orig := append([]byte(nil), base.Image...)
	work, _ := Open(append([]byte(nil), orig...))
	rec := &recorder{inner: work.ImageWriter()}
	if err := work.Remove(testGame, "A", rec); err != nil {
		t.Fatal(err)
	}
	for k := 0; k <= len(rec.writes); k++ {
		img := append([]byte(nil), orig...)
		for _, w := range rec.writes[:k] {
			copy(img[int(w.n)*BlockSize:], w.data)
		}
		c, err := Open(img)
		if err != nil {
			t.Fatalf("k=%d: %v", k, err)
		}
		if _, err := c.Check(true, nil); err != nil {
			t.Fatal(err)
		}
		if p, _ := c.Check(false, nil); len(p) != 0 {
			t.Fatalf("k=%d: %v", k, p)
		}
		if got, err := c.Export(testGame, "A"); err == nil && !bytes.Equal(got, pattern(5000, 1)) {
			t.Fatalf("k=%d: A corrupt", k)
		}
		if _, err := c.Export(testGame, "B"); err != nil {
			t.Fatalf("k=%d: B lost", k)
		}
	}
}
