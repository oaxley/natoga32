// Shared encoding vectors (tests/data/mpu_encoding_vectors.txt)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package isa

import (
	"testing"

	"github.com/natoga32/n32mpu/internal/vectors"
)

func TestVectorsDecode(t *testing.T) {
	vs, err := vectors.Load()
	if err != nil {
		t.Fatal(err)
	}
	seen := map[uint8]bool{}
	for _, v := range vs {
		in, err := Decode(v.Word)
		if v.Illegal {
			if err == nil {
				t.Errorf("line %d: 0x%016X (%s) decodes as legal", v.Line, v.Word, v.Text)
			}
			continue
		}
		if err != nil {
			t.Errorf("line %d: 0x%016X (%s): %v", v.Line, v.Word, v.Text, err)
			continue
		}
		seen[in.Op] = true
		if w := Encode(in); w != v.Word {
			t.Errorf("line %d: re-encoded 0x%016X, want 0x%016X", v.Line, w, v.Word)
		}
		if text, _ := Disasm(v.Word); text != v.Text {
			t.Errorf("line %d: 0x%016X disassembles to %q, want %q", v.Line, v.Word, text, v.Text)
		}
	}
	for op := 0; op < 256; op++ {
		if Table[op].Format != FIllegal && !seen[uint8(op)] {
			t.Errorf("opcode 0x%02X (%s) has no legal vector", op, Table[op].Name)
		}
	}
}

func TestRegNames(t *testing.T) {
	for n := 0; n < RegCount; n++ {
		if got, ok := ParseReg(RegName(n)); !ok || got != n {
			t.Errorf("register %d: %s parses to %d", n, RegName(n), got)
		}
	}
	if _, ok := ParseReg("f16"); ok {
		t.Error("f16 parsed")
	}
	if n, ok := ParseReg("OUT3"); !ok || n != RegOut0+3 {
		t.Error("OUT3")
	}
}
