// The shared encoding vectors: each legal text assembles to its word, and the
// disassembly of every word assembles back to it (round trip)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package asm

import (
	"testing"

	"github.com/natoga32/n32mpu/internal/isa"
	"github.com/natoga32/n32mpu/internal/vectors"
)

// one assembles a program of one instruction at P address 0 and returns its word
func one(t *testing.T, text string) (uint64, error) {
	t.Helper()
	p, err := AssembleSource(text+"\n", "test.s", nil)
	if err != nil {
		return 0, err
	}
	return p.Image.Words[MemP][0], nil
}

func TestVectorsAssemble(t *testing.T) {
	vs, err := vectors.Load()
	if err != nil {
		t.Fatal(err)
	}
	for _, v := range vs {
		if v.Illegal {
			continue
		}
		w, err := one(t, v.Text)
		if err != nil {
			t.Errorf("line %d: %q: %v", v.Line, v.Text, err)
			continue
		}
		if w != v.Word {
			t.Errorf("line %d: %q assembles to 0x%016X, want 0x%016X", v.Line, v.Text, w, v.Word)
		}
	}
}

// TestRoundTripAllOpcodes: for every legal vector word, disassemble then assemble
func TestRoundTrip(t *testing.T) {
	vs, _ := vectors.Load()
	for _, v := range vs {
		if v.Illegal {
			continue
		}
		text, err := isa.Disasm(v.Word)
		if err != nil {
			t.Fatal(err)
		}
		if w, err := one(t, text); err != nil || w != v.Word {
			t.Errorf("line %d: %q -> 0x%016X, %v", v.Line, text, w, err)
		}
	}
}
