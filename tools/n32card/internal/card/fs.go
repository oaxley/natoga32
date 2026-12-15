// Memory card files: directory, FAT chains, crash-safe writes and the check
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package card

import (
	"bytes"
	"errors"
	"fmt"
	"hash/crc32"
	"sort"
)

// Directory entry states and offsets
const (
	StateFree    = 0
	StateWriting = 1
	StateValid   = 2

	eState = 0x00
	eType  = 0x01
	eFirst = 0x02
	eSize  = 0x04
	eGame  = 0x08
	eSeq   = 0x10
	eCRC   = 0x14
	eDate  = 0x18
	eName  = 0x20
)

var (
	ErrNotFound = errors.New("file not found")
	ErrFull     = errors.New("card full")
	ErrDirFull  = errors.New("directory full")
)

// BlockWriter receives every change of a card, one 4 KiB block at a time
type BlockWriter interface {
	WriteBlock(n uint16, data []byte) error
}

type imageWriter struct{ c *Card }

func (w imageWriter) WriteBlock(n uint16, data []byte) error {
	if int(n) >= int(w.c.layout().Blocks) || len(data) != BlockSize {
		return fmt.Errorf("block write %d of %d bytes out of the card", n, len(data))
	}
	copy(w.c.Image[int(n)*BlockSize:], data)
	return nil
}

// ImageWriter returns the default writer: it writes into c.Image
func (c *Card) ImageWriter() BlockWriter { return imageWriter{c} }

// Entry is a directory entry
type Entry struct {
	Slot   int
	State  uint8
	Type   uint8
	First  uint16
	Size   uint32
	GameID uint64
	Seq    uint32
	CRC    uint32
	Date   uint32
	Name   string
}

func parseEntry(slot int, b []byte) Entry {
	return Entry{
		Slot:   slot,
		State:  b[eState],
		Type:   b[eType],
		First:  get16(b, eFirst),
		Size:   get32(b, eSize),
		GameID: uint64(get32(b, eGame)) | uint64(get32(b, eGame+4))<<32,
		Seq:    get32(b, eSeq),
		CRC:    get32(b, eCRC),
		Date:   get32(b, eDate),
		Name:   cString(b[eName : eName+MaxNameSize]),
	}
}

func encodeEntry(b []byte, e Entry) {
	for i := range b[:EntrySize] {
		b[i] = 0
	}
	b[eState] = e.State
	b[eType] = e.Type
	put16(b, eFirst, e.First)
	put32(b, eSize, e.Size)
	put32(b, eGame, uint32(e.GameID))
	put32(b, eGame+4, uint32(e.GameID>>32))
	put32(b, eSeq, e.Seq)
	put32(b, eCRC, e.CRC)
	put32(b, eDate, e.Date)
	copy(b[eName:eName+MaxNameSize], e.Name)
}

// ValidType tells if a file type is allowed: 1-4 or 0x80-0xFF
func ValidType(t uint8) bool { return t >= 1 && t <= 4 || t >= 0x80 }

// ValidName tells if a name is 1-32 bytes without byte 0
func ValidName(name string) bool {
	return len(name) >= 1 && len(name) <= MaxNameSize && indexByte(name, 0) < 0
}

// validRawName applies the name rule to the 32 bytes of an entry
func validRawName(b []byte) bool {
	n := bytes.IndexByte(b, 0)
	if n < 0 {
		return true
	}
	return n > 0 && allZero(b[n:])
}

// blocksOf returns the number of blocks of a file of size bytes
func blocksOf(size uint32) int { return int((uint64(size) + BlockSize - 1) / BlockSize) }

// --- metadata transaction ----------------------------------------------------

// tx holds a working copy of the metadata blocks (header, FAT, directory) and the
// copy as last written, so that each step writes only the blocks it changed
type tx struct {
	c        *Card
	l        Layout
	w        BlockWriter
	m        []byte // working copy of blocks 0 .. DataStart-1
	written  []byte // the same blocks as written to the card
	wasDirty bool
}

func (c *Card) begin(w BlockWriter) *tx {
	l := c.layout()
	if w == nil {
		w = c.ImageWriter()
	}
	n := int(l.DataStart) * BlockSize
	t := &tx{c: c, l: l, w: w,
		m:       append([]byte(nil), c.Image[:n]...),
		written: append([]byte(nil), c.Image[:n]...)}
	t.wasDirty = get16(t.m, hFlags)&FlagDirty != 0
	return t
}

func (t *tx) fat(b uint16) uint16 { return get16(t.m, BlockSize+2*int(b)) }
func (t *tx) setFAT(b, v uint16)  { put16(t.m, BlockSize+2*int(b), v) }
func (t *tx) entry(slot int) []byte {
	o := int(t.l.DirStart)*BlockSize + slot*EntrySize
	return t.m[o : o+EntrySize]
}

// flush writes the changed blocks of [start, start+count)
func (t *tx) flush(start, count uint16) error {
	for b := int(start); b < int(start+count); b++ {
		cur := t.m[b*BlockSize : (b+1)*BlockSize]
		old := t.written[b*BlockSize : (b+1)*BlockSize]
		if bytes.Equal(cur, old) {
			continue
		}
		if err := t.w.WriteBlock(uint16(b), cur); err != nil {
			return err
		}
		copy(old, cur)
	}
	return nil
}

func (t *tx) flushFAT() error { return t.flush(1, t.l.FATBlocks) }
func (t *tx) flushDir() error { return t.flush(t.l.DirStart, DirBlocks) }

// setDirty writes the header with the dirty flag set, unless it already is (3.13 step 1)
func (t *tx) setDirty() error {
	if get16(t.m, hFlags)&FlagDirty != 0 {
		return nil
	}
	put16(t.m, hFlags, get16(t.m, hFlags)|FlagDirty)
	sealHeader(t.m)
	return t.flush(0, 1)
}

// finish writes the header with the free count, the next sequence and the dirty flag (3.13 step 6)
func (t *tx) finish(nextSeq uint32, dirty bool) error {
	flags := get16(t.m, hFlags) &^ FlagDirty
	if dirty {
		flags |= FlagDirty
	}
	put16(t.m, hFlags, flags)
	put16(t.m, hFree, uint16(t.freeCount()))
	put32(t.m, hNextSeq, nextSeq)
	sealHeader(t.m)
	return t.flush(0, 1)
}

func (t *tx) freeCount() int {
	n := 0
	for b := t.l.DataStart; b < t.l.Blocks; b++ {
		if t.fat(b) == fatFree {
			n++
		}
	}
	return n
}

// chain follows the FAT from first and checks it holds exactly blocksOf(size) data blocks
func (t *tx) chain(first uint16, size uint32) ([]uint16, error) {
	want := blocksOf(size)
	if first == 0 {
		if want != 0 {
			return nil, fmt.Errorf("first block 0 for %d bytes", size)
		}
		return nil, nil
	}
	if want == 0 {
		return nil, fmt.Errorf("first block %d for an empty file", first)
	}
	var blocks []uint16
	seen := make(map[uint16]bool)
	b := first
	for {
		if b < t.l.DataStart || b >= t.l.Blocks {
			return nil, fmt.Errorf("block %d out of the data range", b)
		}
		if seen[b] {
			return nil, fmt.Errorf("loop at block %d", b)
		}
		seen[b] = true
		blocks = append(blocks, b)
		v := t.fat(b)
		switch {
		case v == fatFree:
			return nil, fmt.Errorf("block %d is free in the FAT", b)
		case v == fatReserved:
			return nil, fmt.Errorf("block %d is reserved in the FAT", b)
		case len(blocks) > want:
			return nil, fmt.Errorf("chain longer than %d blocks", want)
		case v == fatEnd:
			if len(blocks) != want {
				return nil, fmt.Errorf("chain of %d blocks, size needs %d", len(blocks), want)
			}
			return blocks, nil
		}
		b = v
	}
}

// find returns the slot of the valid entry of a key (highest sequence), or -1
func (t *tx) find(game uint64, name string) int {
	best, bestSeq := -1, uint32(0)
	for s := 0; s < DirEntries; s++ {
		e := parseEntry(s, t.entry(s))
		if e.State == StateValid && e.GameID == game && e.Name == name && (best < 0 || e.Seq > bestSeq) {
			best, bestSeq = s, e.Seq
		}
	}
	return best
}

func (t *tx) maxSeq() uint32 {
	var m uint32
	for s := 0; s < DirEntries; s++ {
		if e := parseEntry(s, t.entry(s)); e.State == StateValid && e.Seq > m {
			m = e.Seq
		}
	}
	return m
}

// freeChain marks the blocks of a chain free, stopping at anything that is not a data link
func (t *tx) freeChain(first uint16) {
	b := first
	for i := 0; i < int(t.l.Blocks) && b >= t.l.DataStart && b < t.l.Blocks; i++ {
		v := t.fat(b)
		if v == fatFree || v == fatReserved {
			return
		}
		t.setFAT(b, fatFree)
		if v == fatEnd {
			return
		}
		b = v
	}
}

// --- files ------------------------------------------------------------------

// List returns the valid entries in slot order
func (c *Card) List() []Entry {
	t := c.begin(nil)
	var list []Entry
	for s := 0; s < DirEntries; s++ {
		if e := parseEntry(s, t.entry(s)); e.State == StateValid {
			list = append(list, e)
		}
	}
	return list
}

// Export returns the data of a file; it checks the chain and the CRC
func (c *Card) Export(gameID uint64, name string) ([]byte, error) {
	t := c.begin(nil)
	slot := t.find(gameID, name)
	if slot < 0 {
		return nil, fmt.Errorf("%w: 0x%016x %q", ErrNotFound, gameID, name)
	}
	e := parseEntry(slot, t.entry(slot))
	blocks, err := t.chain(e.First, e.Size)
	if err != nil {
		return nil, fmt.Errorf("file %q: %v", name, err)
	}
	data := c.readChain(blocks, e.Size)
	if crc32.ChecksumIEEE(data) != e.CRC {
		return nil, fmt.Errorf("file %q: CRC mismatch", name)
	}
	return data, nil
}

func (c *Card) readChain(blocks []uint16, size uint32) []byte {
	data := make([]byte, 0, len(blocks)*BlockSize)
	for _, b := range blocks {
		data = append(data, c.Image[int(b)*BlockSize:(int(b)+1)*BlockSize]...)
	}
	return data[:size]
}

// Import writes a file, replacing the file of the same key, in the order of 3.13
func (c *Card) Import(gameID uint64, name string, typ uint8, data []byte, w BlockWriter) error {
	if !ValidName(name) {
		return fmt.Errorf("name %q: need 1 to %d bytes, no byte 0", name, MaxNameSize)
	}
	if !ValidType(typ) {
		return fmt.Errorf("type %#x: need 1-4 or 0x80-0xFF", typ)
	}
	if uint64(len(data)) > 0xFFFFFFFF {
		return fmt.Errorf("file of %d bytes too big", len(data))
	}
	t := c.begin(w)
	old := t.find(gameID, name)

	// plan: free data blocks and a free directory slot, before any write
	need := blocksOf(uint32(len(data)))
	var blocks []uint16
	for b := t.l.DataStart; b < t.l.Blocks && len(blocks) < need; b++ {
		if t.fat(b) == fatFree {
			blocks = append(blocks, b)
		}
	}
	if len(blocks) < need {
		return fmt.Errorf("%w: %d blocks needed, %d free", ErrFull, need, len(blocks))
	}
	slot := -1
	for s := 0; s < DirEntries && slot < 0; s++ {
		if t.entry(s)[eState] == StateFree {
			slot = s
		}
	}
	if slot < 0 {
		return ErrDirFull
	}
	seq := get32(t.m, hNextSeq)
	if m := t.maxSeq(); seq <= m {
		seq = m + 1
	}

	// 1. header dirty
	if err := t.setDirty(); err != nil {
		return err
	}
	// 2. data blocks, zero padded
	buf := make([]byte, BlockSize)
	for i, b := range blocks {
		for j := range buf {
			buf[j] = 0
		}
		copy(buf, data[i*BlockSize:])
		if err := t.w.WriteBlock(b, buf); err != nil {
			return err
		}
	}
	// 3. FAT
	for i, b := range blocks {
		next := uint16(fatEnd)
		if i+1 < len(blocks) {
			next = blocks[i+1]
		}
		t.setFAT(b, next)
	}
	if err := t.flushFAT(); err != nil {
		return err
	}
	// 4. commit: the new entry in a free slot
	e := Entry{State: StateValid, Type: typ, Size: uint32(len(data)), GameID: gameID, Seq: seq, Name: name}
	if len(blocks) > 0 {
		e.First = blocks[0]
		e.CRC = crc32.ChecksumIEEE(data)
	}
	encodeEntry(t.entry(slot), e)
	if err := t.flushDir(); err != nil {
		return err
	}
	// 5. free the old file
	if old >= 0 {
		if err := t.drop(old); err != nil {
			return err
		}
	}
	// 6. header clean
	return t.finish(seq+1, t.wasDirty)
}

// chainBlocks returns the blocks of the entry at slot, following its FAT chain.
func (t *tx) chainBlocks(slot int) ([]uint16, error) {
	e := parseEntry(slot, t.entry(slot))
	return t.chain(e.First, e.Size)
}

// sharedChain reports whether the blocks of the entry at slot are referenced by any
// other valid entry (a corrupt card can point one entry's chain into another live file's
// blocks). Freeing such a chain would destroy the other file, so drop() must refuse it.
func (t *tx) sharedChain(slot int) (bool, error) {
	blocks, err := t.chainBlocks(slot)
	if err != nil {
		return false, err
	}
	users := make(map[uint16]int)
	for s := 0; s < DirEntries; s++ {
		if s == slot {
			continue
		}
		e := parseEntry(s, t.entry(s))
		if e.State != StateValid {
			continue
		}
		other, err := t.chainBlocks(s)
		if err != nil {
			// an unparseable neighbour is not a live user of these blocks
			continue
		}
		for _, b := range other {
			users[b]++
		}
	}
	for _, b := range blocks {
		if users[b] > 0 {
			return true, nil
		}
	}
	return false, nil
}

// drop frees an entry, then its chain (3.13 step 5). A corrupt card can point one entry's
// chain into another live file's blocks; freeing it would destroy that file, so drop()
// refuses to free a shared chain instead.
func (t *tx) drop(slot int) error {
	first := get16(t.entry(slot), eFirst)
	encodeEntry(t.entry(slot), Entry{})
	if err := t.flushDir(); err != nil {
		return err
	}
	shared, err := t.sharedChain(slot)
	if err != nil {
		return err
	}
	if shared {
		return fmt.Errorf("entry %d: chain shared with another file, not freed", slot)
	}
	t.freeChain(first)
	return t.flushFAT()
}

// Remove deletes a file in the order of 3.13
func (c *Card) Remove(gameID uint64, name string, w BlockWriter) error {
	t := c.begin(w)
	slot := t.find(gameID, name)
	if slot < 0 {
		return fmt.Errorf("%w: 0x%016x %q", ErrNotFound, gameID, name)
	}
	if err := t.setDirty(); err != nil {
		return err
	}
	if err := t.drop(slot); err != nil {
		return err
	}
	return t.finish(get32(t.m, hNextSeq), t.wasDirty)
}

// --- check --------------------------------------------------------------------

// Check applies the rules of 3.12 and checks the file CRCs. It returns the problems
// found. With fix, it repairs the card (FAT blocks, directory blocks, header);
// CRC mismatches are reported, not repaired.
func (c *Card) Check(fix bool, w BlockWriter) ([]string, error) {
	t := c.begin(w)
	var problems []string
	report := func(format string, args ...any) { problems = append(problems, fmt.Sprintf(format, args...)) }

	for b := uint16(0); b < t.l.DataStart; b++ {
		if t.fat(b) != fatReserved {
			report("FAT entry of block %d is %#04x, not reserved", b, t.fat(b))
			t.setFAT(b, fatReserved)
		}
	}

	// entries and their chains
	type live struct {
		e      Entry
		blocks []uint16
	}
	var files []*live
	freeEntry := func(slot int) { encodeEntry(t.entry(slot), Entry{}) }
	for s := 0; s < DirEntries; s++ {
		raw := t.entry(s)
		e := parseEntry(s, raw)
		why := ""
		switch {
		case e.State == StateFree:
			continue
		case e.State == StateWriting:
			why = "being written"
		case e.State != StateValid:
			why = fmt.Sprintf("bad state %d", e.State)
		case !ValidType(e.Type):
			why = fmt.Sprintf("bad type %#x", e.Type)
		case !validRawName(raw[eName : eName+MaxNameSize]):
			why = "bad name"
		}
		if why == "" {
			blocks, err := t.chain(e.First, e.Size)
			if err == nil {
				files = append(files, &live{e, blocks})
				continue
			}
			why = err.Error()
		}
		report("entry %d (%q): %s", s, e.Name, why)
		freeEntry(s)
	}

	// shared blocks: every entry that shares a block is freed
	users := make(map[uint16]int)
	for _, f := range files {
		for _, b := range f.blocks {
			users[b]++
		}
	}
	keep := files[:0]
	for _, f := range files {
		shared := false
		for _, b := range f.blocks {
			shared = shared || users[b] > 1
		}
		if shared {
			report("entry %d (%q): block shared with another file", f.e.Slot, f.e.Name)
			freeEntry(f.e.Slot)
			continue
		}
		keep = append(keep, f)
	}
	files = keep

	// duplicate keys: the higher sequence wins
	type key struct {
		game uint64
		name string
	}
	winner := make(map[key]*live)
	for _, f := range files {
		k := key{f.e.GameID, f.e.Name}
		if w, ok := winner[k]; !ok || f.e.Seq > w.e.Seq {
			winner[k] = f
		}
	}
	keep = files[:0]
	for _, f := range files {
		if winner[key{f.e.GameID, f.e.Name}] != f {
			report("entry %d (%q): duplicate key with a lower sequence", f.e.Slot, f.e.Name)
			freeEntry(f.e.Slot)
			continue
		}
		keep = append(keep, f)
	}
	files = keep

	// orphan blocks
	reached := make(map[uint16]bool)
	var maxSeq uint32
	for _, f := range files {
		for _, b := range f.blocks {
			reached[b] = true
		}
		if f.e.Seq > maxSeq {
			maxSeq = f.e.Seq
		}
	}
	orphans := 0
	for b := t.l.DataStart; b < t.l.Blocks; b++ {
		if t.fat(b) != fatFree && !reached[b] {
			orphans++
			t.setFAT(b, fatFree)
		}
	}
	if orphans > 0 {
		report("%d orphan blocks", orphans)
	}

	// header
	if free := t.freeCount(); int(get16(t.m, hFree)) != free {
		report("free count %d, counted %d", get16(t.m, hFree), free)
	}
	if next := get32(t.m, hNextSeq); next <= maxSeq {
		report("next sequence %d, highest sequence %d", next, maxSeq)
	}
	if t.wasDirty {
		report("dirty flag set")
	}
	repairable := len(problems) > 0

	// file CRCs (not part of the ROM check, never repaired)
	sort.Slice(files, func(i, j int) bool { return files[i].e.Slot < files[j].e.Slot })
	for _, f := range files {
		if crc32.ChecksumIEEE(c.readChain(f.blocks, f.e.Size)) != f.e.CRC {
			report("entry %d (%q): CRC mismatch", f.e.Slot, f.e.Name)
		}
	}

	if !fix || !repairable {
		return problems, nil
	}
	// repaired metadata is in t.m; write it back with the dirty flag protecting the card
	work := append([]byte(nil), t.m...)
	copy(t.m[:BlockSize], t.written[:BlockSize])
	if err := t.setDirty(); err != nil {
		return problems, err
	}
	copy(t.m[BlockSize:], work[BlockSize:])
	if err := t.flushFAT(); err != nil {
		return problems, err
	}
	if err := t.flushDir(); err != nil {
		return problems, err
	}
	return problems, t.finish(maxSeq+1, false)
}
