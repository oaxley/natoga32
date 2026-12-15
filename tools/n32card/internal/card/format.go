// Memory card layout, header and formatting
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.

// Package card reads and writes NATOGA32 memory card images
// (docs/console/memory-card/format.md). It is the reference implementation of the format.
package card

import (
	"encoding/binary"
	"errors"
	"fmt"
	"hash/crc32"
	"unicode/utf8"
)

const (
	BlockSize   = 4096 // bytes per block
	EntrySize   = 64   // bytes per directory entry
	HeaderSize  = 128  // bytes of block 0 used by the header
	DirBlocks   = 16   // directory blocks on every card
	DirEntries  = DirBlocks * BlockSize / EntrySize
	Version     = 0x10 // format version 1.0, BCD
	Magic       = "N32M"
	FlagDirty   = 0x0001
	MaxNameSize = 32
	MaxLabel    = 32

	serialMask = 0x3FFFFFFF

	fatFree     = 0x0000
	fatEnd      = 0xFFFF
	fatReserved = 0xFFFE

	// header offsets
	hMagic     = 0x00
	hVersion   = 0x04
	hType      = 0x05
	hFlags     = 0x06
	hSerial    = 0x08
	hBlocks    = 0x0C
	hFree      = 0x0E
	hFATStart  = 0x10
	hFATCount  = 0x12
	hDirStart  = 0x14
	hDirCount  = 0x16
	hDataStart = 0x18
	hReserved1 = 0x1A
	hNextSeq   = 0x1C
	hDate      = 0x20
	hLabel     = 0x24
	hReserved2 = 0x44
	hCRC       = 0x7C
)

// File types
const (
	TypeSave     = 1
	TypeReplay   = 2
	TypeSettings = 3
	TypeUser     = 4
)

// ErrFormat means the image is not a formatted card (MC_ERR_FORMAT)
var ErrFormat = errors.New("card not formatted")

// Layout is the block layout of one card size
type Layout struct {
	MiB       int
	Type      uint8
	Blocks    uint16
	FATBlocks uint16
	DirStart  uint16
	DataStart uint16
}

// Layouts of the four card sizes (spec 13 3.9)
var Layouts = []Layout{
	{16, 0, 4096, 2, 3, 19},
	{32, 1, 8192, 4, 5, 21},
	{64, 2, 16384, 8, 9, 25},
	{128, 3, 32768, 16, 17, 33},
}

// LayoutOfSize returns the layout of a card size in MiB
func LayoutOfSize(mib int) (Layout, bool) {
	for _, l := range Layouts {
		if l.MiB == mib {
			return l, true
		}
	}
	return Layout{}, false
}

// Card is a memory card image held in memory
type Card struct {
	Image []byte
}

const base62 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"

// PackSerial packs a 5-character base62 serial number, first character in bits 29-24
func PackSerial(s string) (uint32, error) {
	if len(s) != 5 {
		return 0, fmt.Errorf("serial %q: need 5 characters 0-9, A-Z, a-z", s)
	}
	var v uint32
	for i := 0; i < 5; i++ {
		d := indexByte(base62, s[i])
		if d < 0 {
			return 0, fmt.Errorf("serial %q: need 5 characters 0-9, A-Z, a-z", s)
		}
		v = v<<6 | uint32(d)
	}
	return v, nil
}

func indexByte(s string, c byte) int {
	for i := 0; i < len(s); i++ {
		if s[i] == c {
			return i
		}
	}
	return -1
}

// validSerial tells if v is a packed serial: bits 31-30 = 0, every digit 0-61
func validSerial(v uint32) bool {
	if v&^serialMask != 0 {
		return false
	}
	for i := 0; i < 5; i++ {
		if (v>>(6*i))&63 > 61 {
			return false
		}
	}
	return true
}

// UnpackSerial returns the 5 characters of a packed serial ('?' for a digit above 61)
func UnpackSerial(v uint32) string {
	b := make([]byte, 5)
	for i := 4; i >= 0; i-- {
		d := v & 63
		if d > 61 {
			b[i] = '?'
		} else {
			b[i] = base62[d]
		}
		v >>= 6
	}
	return string(b)
}

// Format returns a fresh card image of size MiB
func Format(size int, serial uint32, label string, date uint32) (*Card, error) {
	l, ok := LayoutOfSize(size)
	if !ok {
		return nil, fmt.Errorf("card size %d MiB: need 16, 32, 64 or 128", size)
	}
	if !validSerial(serial) {
		return nil, fmt.Errorf("serial %#x is not a packed base62 serial", serial)
	}
	if len(label) > MaxLabel || !utf8.ValidString(label) || indexByte(label, 0) >= 0 {
		return nil, fmt.Errorf("label %q: need at most %d bytes of UTF-8, no byte 0", label, MaxLabel)
	}
	img := make([]byte, int(l.Blocks)*BlockSize)
	copy(img[hMagic:], Magic)
	img[hVersion] = Version
	img[hType] = l.Type
	put32(img, hSerial, serial)
	put16(img, hBlocks, l.Blocks)
	put16(img, hFree, l.Blocks-l.DataStart)
	put16(img, hFATStart, 1)
	put16(img, hFATCount, l.FATBlocks)
	put16(img, hDirStart, l.DirStart)
	put16(img, hDirCount, DirBlocks)
	put16(img, hDataStart, l.DataStart)
	put32(img, hNextSeq, 1)
	put32(img, hDate, date)
	copy(img[hLabel:hLabel+MaxLabel], label)
	sealHeader(img)
	for b := 0; b < int(l.DataStart); b++ {
		put16(img, BlockSize+2*b, fatReserved)
	}
	return &Card{Image: img}, nil
}

// Open checks the header of a card image; the card uses the slice as is
func Open(image []byte) (*Card, error) {
	if err := checkHeader(image); err != nil {
		return nil, err
	}
	return &Card{Image: image}, nil
}

// checkHeader applies the valid-header rule of 3.9
func checkHeader(img []byte) error {
	if len(img) < BlockSize {
		return fmt.Errorf("%w: image of %d bytes", ErrFormat, len(img))
	}
	if string(img[hMagic:hMagic+4]) != Magic || img[hVersion] != Version {
		return fmt.Errorf("%w: bad magic or version", ErrFormat)
	}
	if img[hType] > 3 {
		return fmt.Errorf("%w: card type %d", ErrFormat, img[hType])
	}
	l := Layouts[img[hType]]
	if get16(img, hBlocks) != l.Blocks || get16(img, hFATStart) != 1 ||
		get16(img, hFATCount) != l.FATBlocks || get16(img, hDirStart) != l.DirStart ||
		get16(img, hDirCount) != DirBlocks || get16(img, hDataStart) != l.DataStart {
		return fmt.Errorf("%w: layout fields do not match card type %d", ErrFormat, l.Type)
	}
	if get16(img, hReserved1) != 0 || !allZero(img[hReserved2:hCRC]) {
		return fmt.Errorf("%w: reserved fields not 0", ErrFormat)
	}
	if get32(img, hCRC) != crc32.ChecksumIEEE(img[0:hCRC]) {
		return fmt.Errorf("%w: header CRC", ErrFormat)
	}
	if len(img) != int(l.Blocks)*BlockSize {
		return fmt.Errorf("%w: image of %d bytes, a %d MiB card needs %d", ErrFormat, len(img), l.MiB, int(l.Blocks)*BlockSize)
	}
	return nil
}

// sealHeader writes the header CRC
func sealHeader(img []byte) {
	put32(img, hCRC, crc32.ChecksumIEEE(img[0:hCRC]))
}

// Header fields of an open card

func (c *Card) layout() Layout   { return Layouts[c.Image[hType]] }
func (c *Card) Layout() Layout   { return c.layout() }
func (c *Card) Serial() uint32   { return get32(c.Image, hSerial) }
func (c *Card) Dirty() bool      { return get16(c.Image, hFlags)&FlagDirty != 0 }
func (c *Card) FreeHint() uint16 { return get16(c.Image, hFree) }
func (c *Card) NextSeq() uint32  { return get32(c.Image, hNextSeq) }
func (c *Card) Date() uint32     { return get32(c.Image, hDate) }
func (c *Card) Label() string    { return cString(c.Image[hLabel : hLabel+MaxLabel]) }

// fat returns the FAT entry of block b
func (c *Card) fat(b uint16) uint16 { return get16(c.Image, BlockSize+2*int(b)) }

func (c *Card) setFAT(b, v uint16) { put16(c.Image, BlockSize+2*int(b), v) }

// entryOffset returns the image offset of a directory slot
func (c *Card) entryOffset(slot int) int {
	return int(c.layout().DirStart)*BlockSize + slot*EntrySize
}

func get16(b []byte, off int) uint16    { return binary.LittleEndian.Uint16(b[off:]) }
func get32(b []byte, off int) uint32    { return binary.LittleEndian.Uint32(b[off:]) }
func put16(b []byte, off int, v uint16) { binary.LittleEndian.PutUint16(b[off:], v) }
func put32(b []byte, off int, v uint32) { binary.LittleEndian.PutUint32(b[off:], v) }

func allZero(b []byte) bool {
	for _, x := range b {
		if x != 0 {
			return false
		}
	}
	return true
}

// cString returns the bytes before the first 0
func cString(b []byte) string {
	for i, x := range b {
		if x == 0 {
			return string(b[:i])
		}
	}
	return string(b)
}
