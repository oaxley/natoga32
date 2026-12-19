package assembler

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// assembleSource assembles src with the given output format and returns
// the output bytes, the combined n32asm output and the run error.
func assembleSource(t *testing.T, n32asm, src, format string) ([]byte, string, error) {
	t.Helper()
	dir := t.TempDir()
	input := filepath.Join(dir, "in.s")
	output := filepath.Join(dir, "out.bin")
	if err := os.WriteFile(input, []byte(src), 0o644); err != nil {
		t.Fatal(err)
	}
	out, err := exec.Command(n32asm, input, "-f", format, "-o", output).CombinedOutput()
	if err != nil {
		return nil, string(out), err
	}
	data, readErr := os.ReadFile(output)
	if readErr != nil {
		t.Fatal(readErr)
	}
	if format == "rscv" {
		data = rscvText(t, data)
	}
	return data, string(out), nil
}

// rscvText returns the bytes of the .text section of an RSCV chunk
func rscvText(t *testing.T, chunk []byte) []byte {
	t.Helper()
	sections, err := parseRscvChunk(chunk)
	if err != nil {
		t.Fatal(err)
	}
	for _, sec := range sections {
		if sec.Name == ".text" {
			return sec.Data
		}
	}
	t.Fatalf("no .text section in the RSCV chunk")
	return nil
}

func TestCsrImmediateEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		name string
		src  string
		want []byte
	}{
		{"csrwi", "csrwi 0x305, 5", []byte{0x73, 0xd0, 0x52, 0x30}},
		{"csrsi", "csrsi 0x300, 8", []byte{0x73, 0x60, 0x04, 0x30}},
		{"csrci", "csrci 0x344, 31", []byte{0x73, 0xf0, 0x4f, 0x34}},
		{"csrrwi numeric uimm", "csrrwi a0, 0x340, 3", []byte{0x73, 0xd5, 0x01, 0x34}},
		{"csrrsi uimm 5", "csrrsi a1, 0x304, 5", []byte{0xf3, 0xe5, 0x42, 0x30}},
		{"csrrci symbolic uimm", ".equ BIT, 2\ncsrrci a2, 0x305, BIT", []byte{0x73, 0x76, 0x51, 0x30}},
		{"csrrci symbolic csr", ".equ MTVEC, 0x305\ncsrrci a2, MTVEC, 2", []byte{0x73, 0x76, 0x51, 0x30}},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".text\n"+tt.src+"\n", "rscv")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// CSR instructions use the standard order "op rd, csr, rs1" (register form)
func TestCsrRegisterEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"csrrw t0, 0x300, a0", []byte{0xf3, 0x12, 0x05, 0x30}}, // 0x300512F3
		{"csrrs t1, 0x304, a1", []byte{0x73, 0xa3, 0x45, 0x30}}, // 0x3045A373
		{"csrrc t2, 0x305, a2", []byte{0xf3, 0x33, 0x56, 0x30}}, // 0x305633F3
		{"csrr t1, 0x342", []byte{0x73, 0x23, 0x20, 0x34}},      // csrrs t1, mcause, zero
		{"csrw 0x305, t0", []byte{0x73, 0x90, 0x52, 0x30}},      // csrrw zero, mtvec, t0
		{"csrs 0x300, a1", []byte{0x73, 0xa0, 0x05, 0x30}},      // csrrs zero, mstatus, a1
		{"csrc 0x300, a1", []byte{0x73, 0xb0, 0x05, 0x30}},      // csrrc zero, mstatus, a1
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// The old operand order "op rd, rs1/uimm, csr" is rejected, never encoded
func TestCsrOldOrderRejected(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"csrrw t0, a0, 0x300", "csrrw: the CSR operand 'a0' is a register; the order is csrrw rd, csr, rs1"},
		{"csrrs t1, zero, 0x341", "csrrs: the CSR operand 'zero' is a register; the order is csrrs rd, csr, rs1"},
		{"csrrc t2, a2, 0x305", "the order is csrrc rd, csr, rs1"},
		{"csrrw t0, 0x300, 0x305", "expected a register"},
		{"csrrwi a0, x5, 0x300", "csrrwi: the CSR operand 'x5' is a register; the order is csrrwi rd, csr, uimm"},
		{"csrrsi a0, 0x300, x5", "csrrsi: uimm must be a number (0..31), not register x5"},
		{"csrrwi a0, 3, 0x340", "csrrwi immediate 832 out of range (0..31) (old order rd, uimm, csr? the order is csrrwi rd, csr, uimm)"},
		{"csrrci a0, 5, 40", "csrrci immediate 40 out of range (0..31)"},
		{"csrrw a0, 0x300", "csrrw expects 3 operands (rd, csr, rs1)"},
		{"csrrwi a0, 0x300", "csrrwi expects 3 operands (rd, csr, uimm)"},
		{"csrw t0, 0x305", "the CSR operand 't0' is a register"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
			if !strings.Contains(out, "in.s:2:") {
				t.Errorf("expected the location in.s:2 in output, got:\n%s", out)
			}
		})
	}
}

func TestCsrImmediateOutOfRange(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	for _, src := range []string{"csrwi 0x305, 32", "csrrsi a0, 0x300, -1"} {
		_, out, err := assembleSource(t, n32asm, ".text\n"+src+"\n", "rscv")
		if err == nil {
			t.Errorf("%q: expected an error, assembled fine", src)
			continue
		}
		if !strings.Contains(out, "out of range") {
			t.Errorf("%q: expected 'out of range' in output, got:\n%s", src, out)
		}
	}
}

// System instructions with a fixed funct12 field: ecall (0x000), wfi (0x105), mret (0x302)
func TestSystemInstructionEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"ecall", []byte{0x73, 0x00, 0x00, 0x00}},  // 0x00000073
		{"ebreak", []byte{0x73, 0x00, 0x10, 0x00}}, // 0x00100073
		{"wfi", []byte{0x73, 0x00, 0x50, 0x10}},    // 0x10500073
		{"mret", []byte{0x73, 0x00, 0x20, 0x30}},   // 0x30200073
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// fence pred, succ: pred in bits 27:24, succ in bits 23:20 (i=8, o=4, r=2, w=1).
// fence alone is fence iorw, iorw. fence.i has funct3 001 and no operand.
func TestFenceEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"fence", []byte{0x0f, 0x00, 0xf0, 0x0f}},            // 0x0FF0000F
		{"fence iorw, iorw", []byte{0x0f, 0x00, 0xf0, 0x0f}}, // same word
		{"fence rw, rw", []byte{0x0f, 0x00, 0x30, 0x03}},     // 0x0330000F
		{"fence w, r", []byte{0x0f, 0x00, 0x20, 0x01}},       // 0x0120000F
		{"fence i, o", []byte{0x0f, 0x00, 0x40, 0x08}},       // 0x0840000F
		{"fence wr, ow", []byte{0x0f, 0x00, 0x50, 0x03}},     // any letter order: 0x0350000F
		{"fence 0, w", []byte{0x0f, 0x00, 0x10, 0x00}},       // empty set, as printed by the disassembler: 0x0010000F
		{"fence.i", []byte{0x0f, 0x10, 0x00, 0x00}},          // 0x0000100F
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// Bad fence operands, and operands given to fence.i or ebreak, are errors
func TestFenceInvalid(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"fence rw", "fence expects 0 or 2 operands (pred, succ)"},
		{"fence rw, rw, rw", "fence expects 0 or 2 operands (pred, succ)"},
		{"fence rx, w", "invalid fence set 'rx'"},
		{"fence rr, w", "invalid fence set 'rr'"},
		{"fence 3, w", "invalid fence set"},
		{"fence.i a0", "fence.i takes no operands"},
		{"ebreak 1", "ebreak takes no operands"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
		})
	}
}

// -O keeps the instruction after a replacement, and only drops a move with no effect
func TestOptimizerEndToEnd(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	dir := t.TempDir()
	input := filepath.Join(dir, "in.s")
	output := filepath.Join(dir, "out.rom")
	src := ".rom\nadd t0, t1, zero\nli a0, 1\nli a1, 2\nmv t2, t0\nmv t0, t2\n"
	if err := os.WriteFile(input, []byte(src), 0o644); err != nil {
		t.Fatal(err)
	}
	if out, err := exec.Command(n32asm, input, "-O", "-f", "rom", "-o", output).CombinedOutput(); err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	data, err := os.ReadFile(output)
	if err != nil {
		t.Fatal(err)
	}
	want := []byte{
		0x93, 0x02, 0x03, 0x00, // addi t0, t1, 0 (was add t0, t1, zero)
		0x13, 0x05, 0x10, 0x00, // addi a0, zero, 1
		0x93, 0x05, 0x20, 0x00, // addi a1, zero, 2
		0x93, 0x83, 0x02, 0x00, // addi t2, t0, 0 (the mv t0, t2 after it is dropped)
	}
	if !bytes.Equal(data, want) {
		t.Errorf("-O output = % x, want % x", data, want)
	}
}

// A recursive macro with no end stops with an error; one that ends through .if works
func TestRecursiveMacro(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	errors := []struct {
		name, src, want string
	}{
		{"self", ".macro boom\nboom\n.endm\n.rom\nboom", "macro 'boom' expanded too deeply"},
		{"mutual", ".macro a\nb\n.endm\n.macro b\na\n.endm\n.rom\na", "expanded too deeply"},
	}
	for _, tt := range errors {
		t.Run(tt.name, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) || !strings.Contains(out, "in.s:") {
				t.Errorf("expected %q with the file name in output, got:\n%s", tt.want, out)
			}
		})
	}

	t.Run("ends through .if", func(t *testing.T) {
		src := ".macro cnt n\n.if \\n > 0\naddi a0, a0, \\n\ncnt \\n - 1\n.endif\n.endm\n.rom\ncnt 3\n"
		data, out, err := assembleSource(t, n32asm, src, "rom")
		if err != nil {
			t.Fatalf("assembling failed: %v\n%s", err, out)
		}
		want := []byte{
			0x13, 0x05, 0x35, 0x00, // addi a0, a0, 3
			0x13, 0x05, 0x25, 0x00, // addi a0, a0, 2
			0x13, 0x05, 0x15, 0x00, // addi a0, a0, 1
		}
		if !bytes.Equal(data, want) {
			t.Errorf("% x, want % x", data, want)
		}
	})
}

// \@ gives each expansion of a macro its own labels
func TestMacroUniqueLabels(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	src := ".macro SKIP r\nbeqz \\r, s\\@\naddi \\r, \\r, 1\ns\\@:\n.endm\n.rom\nSKIP a0\nSKIP a1\n"
	data, out, err := assembleSource(t, n32asm, src, "rom")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{
		0x63, 0x04, 0x05, 0x00, // beqz a0, +8 (s0)
		0x13, 0x05, 0x15, 0x00, // addi a0, a0, 1
		0x63, 0x84, 0x05, 0x00, // beqz a1, +8 (s1)
		0x93, 0x85, 0x15, 0x00, // addi a1, a1, 1
	}
	if !bytes.Equal(data, want) {
		t.Errorf("% x, want % x", data, want)
	}
}

// Every operator works in branch/jal targets and in immediates, and so does $.
// Each source is padded so that the instruction under test is at 0x10.
func TestExpressionOperands(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	pad := "nop\nnop\nnop\nnop\n"
	tests := []struct {
		src  string
		want uint32
	}{
		// branch targets: beq a0, a1, 0x18 is +8 = 0x00B50463
		{"beq a0, a1, 3 << 3", 0x00B50463},
		{"beq a0, a1, 0x10 | 8", 0x00B50463},
		{"beq a0, a1, 0x1F & 0x18", 0x00B50463},
		{"beq a0, a1, 0x10 ^ 8", 0x00B50463},
		{"beq a0, a1, 0xC0 >> 3", 0x00B50463},
		{"beq a0, a1, 0x118 % 0x100", 0x00B50463},
		{"beq a0, a1, $ + 8", 0x00B50463},
		// jal targets: jal ra, 0x18 is +8 = 0x008000EF
		{"jal ra, 3 << 3", 0x008000EF},
		{"jal 0x10 | 8", 0x008000EF},
		// $ in immediates is the address of the instruction (0x10)
		{"addi a0, a0, $", 0x01050513},
		{"addi a0, a0, $ + 4", 0x01450513},
		{"lui a0, $", 0x00010537},
		{"lw a0, $(sp)", 0x01012503},
		{"sw a0, $(sp)", 0x00A12823},
		// % in immediates
		{"addi a0, a0, 23 % 8", 0x00750513},
		// precedence and grouping
		{"addi a0, a0, 1 + 2 * 3", 0x00750513},
		{"addi a0, a0, (1 + 2) << 2", 0x00C50513},
		{"addi a0, a0, -(2 | 1)", 0xFFD50513},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+pad+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if len(data) != 20 {
				t.Fatalf("expected 20 bytes, got %d", len(data))
			}
			got := uint32(data[16]) | uint32(data[17])<<8 | uint32(data[18])<<16 | uint32(data[19])<<24
			if got != tt.want {
				t.Errorf("0x%08X, want 0x%08X", got, tt.want)
			}
		})
	}
}

// Data directives share the evaluator: every operator works there too
func TestDataDirectiveOperators(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	src := ".rom\n.word 1 << 3, 0xF0 | 0xF, 0xFF & 0x3C, 6 ^ 3, -8 >> 1, 7 % 4\n.byte 0x80 >> 4, $\n"
	data, out, err := assembleSource(t, n32asm, src, "rom")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{
		0x08, 0, 0, 0, 0xFF, 0, 0, 0, 0x3C, 0, 0, 0,
		0x05, 0, 0, 0, 0xFC, 0xFF, 0xFF, 0xFF, 0x03, 0, 0, 0,
		0x08, 0x19, // $ is the address of the second .byte value (0x19)
	}
	if !bytes.Equal(data, want) {
		t.Errorf("% x, want % x", data, want)
	}
}

// An immediate or offset that does not fit its field is an error, never cut
func TestImmediateRangeErrors(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"addi a0, a0, 2048", "addi immediate 2048 out of range (-2048..2047)"},
		{"addi a0, a0, -2049", "addi immediate -2049 out of range (-2048..2047)"},
		{"andi a0, a0, 0xFFF", "andi immediate 4095 out of range (-2048..2047)"},
		{"lw a0, 5000(sp)", "lw immediate 5000 out of range (-2048..2047)"},
		{"lw a0, -3000(sp)", "lw immediate -3000 out of range (-2048..2047)"},
		{"sw a0, 2048(sp)", "sw immediate 2048 out of range (-2048..2047)"},
		{"jalr ra, 4096(a0)", "jalr immediate 4096 out of range (-2048..2047)"},
		{"lui a0, 0x100000", "lui immediate 1048576 out of range (-524288..1048575)"},
		{"auipc a0, -524289", "auipc immediate -524289 out of range (-524288..1048575)"},
		{"csrrw a0, 0x1000, a1", "CSR number 0x1000 out of range (0..0xfff)"},
		{"csrrs a0, -1, a1", "CSR number -0x1 out of range (0..0xfff)"},
		{"beq a0, a1, $ + 4096", "beq offset 4096 out of range (-4096..4094)"},
		{"bne a0, a1, $ - 4098", "bne offset -4098 out of range (-4096..4094)"},
		{"beq a0, a1, $ + 3", "beq offset 3 is odd"},
		{"jal ra, $ + 0x100000", "jal offset 1048576 out of range (-1048576..1048574)"},
		{"j $ - 0x100002", "jal offset -1048578 out of range (-1048576..1048574)"},
		{"jal $ + 1", "jal offset 1 is odd"},
		{"beqz a0, $ + 5000", "beq offset 5000 out of range (-4096..4094)"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
			if !strings.Contains(out, "in.s:2:") {
				t.Errorf("expected the location in.s:2 in output, got:\n%s", out)
			}
		})
	}
}

// The ends of each range, and relocation modifiers, still assemble
func TestImmediateRangeLimits(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"addi a0, a0, 2047", []byte{0x13, 0x05, 0xF5, 0x7F}},
		{"addi a0, a0, -2048", []byte{0x13, 0x05, 0x05, 0x80}},
		{"sw a0, -2048(sp)", []byte{0x23, 0x20, 0xA1, 0x80}},
		{"lui a0, 0xFFFFF", []byte{0x37, 0xF5, 0xFF, 0xFF}},
		{"lui a0, -1", []byte{0x37, 0xF5, 0xFF, 0xFF}},
		{"csrrw a0, 0xFFF, a1", []byte{0x73, 0x95, 0xF5, 0xFF}},
		{"beq a0, a1, $ + 4094", []byte{0xE3, 0x0F, 0xB5, 0x7E}},
		{"beq a0, a1, $ - 4096", []byte{0x63, 0x00, 0xB5, 0x80}},
		{"jal x0, $ + 0xFFFFE", []byte{0x6F, 0xF0, 0xFF, 0x7F}},
		{"jal x0, $ - 0x100000", []byte{0x6F, 0x00, 0x00, 0x80}},
		// %lo gives 0..4095 and %hi up to 0xFFFFF on purpose
		{".equ X, 0x12345FFF\nlui a0, %hi(X)\naddi a0, a0, %lo(X)", []byte{0x37, 0x65, 0x34, 0x12, 0x13, 0x05, 0xF5, 0xFF}},
		{"li a0, 0xFFFFFFFF", []byte{0x13, 0x05, 0xF0, 0xFF}}, // li a0, -1
		{"li a0, 0x80000000", []byte{0x37, 0x05, 0x00, 0x80}},
		{"li a0, 0x7FFFFFFF", []byte{0x37, 0x05, 0x00, 0x80, 0x13, 0x05, 0xF5, 0xFF}},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("% x, want % x", data, tt.want)
			}
		})
	}
}

// A pseudo-instruction with a wrong operand count says so, and never drops operands
func TestPseudoOperandCount(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"beqz a0", "beqz expects 2 operands (rs, label), got 1"},
		{"bgt a0, a1", "bgt expects 3 operands (rs, rt, label), got 2"},
		{"li a0", "li expects 2 operands (rd, imm), got 1"},
		{"li a0, 1, 2", "li expects 2 operands (rd, imm), got 3"},
		{"la a0", "la expects 2 operands (rd, symbol), got 1"},
		{"mv a0, a1, a2", "mv expects 2 operands (rd, rs), got 3"},
		{"not a0", "not expects 2 operands (rd, rs), got 1"},
		{"seqz a0", "seqz expects 2 operands (rd, rs), got 1"},
		{"nop a0", "nop expects no operands, got 1"},
		{"ret ra", "ret expects no operands, got 1"},
		{"call", "call expects 1 operand (symbol), got 0"},
		{"j", "j expects 1 operand (label), got 0"},
		{"jr a0, a1", "jr expects 1 operand (rs), got 2"},
		{"csrr a0", "csrr expects 2 operands (rd, csr), got 1"},
		{"csrr a0, 0x300, a1", "csrr expects 2 operands (rd, csr), got 3"},
		{"csrw 0x300", "csrw expects 2 operands (csr, rs), got 1"},
		{"csrwi 0x300, 1, 2", "csrwi expects 2 operands (csr, uimm), got 3"},
		{"syscall 1, 2", "syscall expects 0 or 1 operand ([N or rs]), got 2"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
			if !strings.Contains(out, "in.s:2:") {
				t.Errorf("expected the location in.s:2 in output, got:\n%s", out)
			}
		})
	}
}

// A data value that does not fit its size (signed or unsigned) is an error, never cut
func TestDataDirectiveRange(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	errors := []struct {
		src  string
		want string
	}{
		{".byte 256", ".byte value 256 out of range (-128..255)"},
		{".byte -129", ".byte value -129 out of range (-128..255)"},
		{".half 0x10000", ".half value 65536 out of range (-32768..65535)"},
		{".short -32769", ".short value -32769 out of range (-32768..65535)"},
		{".word 0x100000000", ".word value 4294967296 out of range (-2147483648..4294967295)"},
		{".word -0x80000001", ".word value -2147483649 out of range"},
	}
	for _, tt := range errors {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
			if !strings.Contains(out, "in.s:2:") {
				t.Errorf("expected the location in.s:2 in output, got:\n%s", out)
			}
		})
	}

	src := ".byte 255, -128, -1\n.half 65535, -32768\n.word 0xFFFFFFFF, -2147483648\n"
	data, out, err := assembleSource(t, n32asm, ".rom\n"+src, "rom")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{0xFF, 0x80, 0xFF, 0xFF, 0xFF, 0x00, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x80}
	if !bytes.Equal(data, want) {
		t.Errorf("% x, want % x", data, want)
	}
}

// li of a value whose low 12 bits are 0 is a single lui
func TestLiWithoutUselessAddi(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"li a0, 0x80000000", []byte{0x37, 0x05, 0x00, 0x80}},                         // lui a0, 0x80000
		{"li a0, 0x12345000", []byte{0x37, 0x55, 0x34, 0x12}},                         // lui a0, 0x12345
		{"li a0, 4096", []byte{0x37, 0x15, 0x00, 0x00}},                               // lui a0, 1
		{"li a0, 0x12345678", []byte{0x37, 0x55, 0x34, 0x12, 0x13, 0x05, 0x85, 0x67}}, // lui + addi
		{"li a0, 5", []byte{0x13, 0x05, 0x50, 0x00}},                                  // addi
		{"li a0, 0", []byte{0x13, 0x05, 0x00, 0x00}},                                  // addi a0, x0, 0
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("% x, want % x", data, tt.want)
			}
		})
	}
}

// An assembly error prints the error only; a bad command line still prints the usage
func TestErrorDoesNotPrintUsage(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	_, out, err := assembleSource(t, n32asm, ".rom\nadd a0, a1, a99\n", "rom")
	if err == nil {
		t.Fatalf("expected an error, assembled fine")
	}
	if !strings.Contains(out, "'a99' is not a register") {
		t.Errorf("expected the error in output, got:\n%s", out)
	}
	if strings.Contains(out, "Usage:") {
		t.Errorf("the usage text is printed after an assembly error:\n%s", out)
	}

	out2, err := exec.Command(n32asm, "--no-such-flag").CombinedOutput()
	if err == nil {
		t.Fatalf("expected an error for an unknown flag")
	}
	if !strings.Contains(string(out2), "Usage:") {
		t.Errorf("expected the usage text for a bad command line, got:\n%s", out2)
	}
}

// A register operand that is not a register name is an error, never x0
func TestUnknownRegisterIsAnError(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"add a0, a1, a99", "'a99' is not a register"},    // R, rs2
		{"add q0, a1, a2", "'q0' is not a register"},      // R, rd
		{"sub a0, x32, a2", "'x32' is not a register"},    // R, rs1
		{"clz a0, foo", "'foo' is not a register"},        // RU
		{"sleep.t a0, bar", "'bar' is not a register"},    // R2
		{"addi a0, b1, 1", "'b1' is not a register"},      // I
		{"addi 5, a0, 1", "expected a register"},          // I, number as rd
		{"lw a0, 0(spp)", "'spp' is not a register"},      // I, offset(base)
		{"jalr a0, spp, 0", "'spp' is not a register"},    // I, jalr rd, rs1, imm
		{"slli a0, t9, 1", "'t9' is not a register"},      // I2
		{"sw a0, 4(sb)", "'sb' is not a register"},        // S, base
		{"sw r0, 4(sp)", "'r0' is not a register"},        // S, rs2
		{"beq a0, a8, 0", "'a8' is not a register"},       // B
		{"lui s12, 1", "'s12' is not a register"},         // U
		{"jal rr, 0", "'rr' is not a register"},           // J
		{"jalr t7, 0(ra)", "'t7' is not a register"},      // jalr
		{"csrrwi tt, 0x300, 5", "'tt' is not a register"}, // CSR immediate rd
		{"csrrw a0, 0x300, a9", "'a9' is not a register"}, // CSR register form
		{"mv a0, a1x", "'a1x' is not a register"},         // pseudo
		{"label: add a0, label, a1", "'label' is not a register"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
			if !strings.Contains(out, "in.s:2:") {
				t.Errorf("expected the location in.s:2 in output, got:\n%s", out)
			}
		})
	}
}

// Register names are case-insensitive, and x0..x31 and ABI names all work
func TestRegisterNames(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	for _, src := range []string{"add x31, zero, fp", "add T6, X0, s0", "add t6, x0, x8"} {
		t.Run(src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if want := []byte{0xb3, 0x0f, 0x80, 0x00}; !bytes.Equal(data, want) { // add x31, x0, x8
				t.Errorf("% x, want % x", data, want)
			}
		})
	}
}

// .space, .align, .org and .equ take full expressions
func TestLayoutDirectiveExpressions(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		name string
		src  string
		want []byte
	}{
		{"space expr", ".byte 1\n.space 1 + 2\n.byte 2", []byte{1, 0, 0, 0, 2}},
		{"space equ", ".equ N, 2\n.byte 1\n.space N\n.byte 2", []byte{1, 0, 0, 2}},
		{"space label diff", "a: .byte 1, 2\nb: .space b - a\n.byte 3", []byte{1, 2, 0, 0, 3}},
		{"align expr", ".byte 1\n.align 1 + 1\n.byte 2", []byte{1, 0, 0, 0, 2}},
		{"align equ", ".equ A, 3\n.byte 1\n.align A\n.byte 2", []byte{1, 0, 0, 0, 0, 0, 0, 0, 2}},
		{"org expr", ".byte 1\n.org 2 * 2\n.byte 2", []byte{1, 0, 0, 0, 2}},
		{"org dollar", ".byte 1\n.org $ + 2\n.byte 2", []byte{1, 0, 0, 2}},
		{"org equ", ".equ START, 3\n.org START\n.byte 2", []byte{0, 0, 0, 2}},
		{"equ negative", ".equ M, -2\n.word M", []byte{0xFE, 0xFF, 0xFF, 0xFF}},
		{"equ char", ".equ C, 'A'\n.byte C", []byte{0x41}},
		{"equ expr", ".equ X, (1 << 4) | 3\n.byte X", []byte{0x13}},
		{"equ of equ", ".equ X, 5\n.equ Y, X * 2\n.byte Y", []byte{10}},
		{"equ of label", "here: .byte 7\n.equ H, here + 1\n.byte H", []byte{7, 1}},
		{"equ in addi", ".equ M, -2\naddi a0, a0, M", []byte{0x13, 0x05, 0xE5, 0xFF}},
		{"set", ".set S, 1 + 1\n.byte S", []byte{2}},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("% x, want % x", data, tt.want)
			}
		})
	}
}

// Bad operands of .space, .align, .org and .equ are errors, not ignored
func TestLayoutDirectiveErrors(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{".space", ".space expects 1 operand"},
		{".space -1", ".space size -1 is negative"},
		{".space nothing\nlater: nop", "undefined symbol 'nothing'"},
		{".space 1 / 0", "division by zero"},
		{".align", ".align expects 1 operand"},
		{".align 32", ".align 32 out of range (0..31)"},
		{".align -1", ".align -1 out of range (0..31)"},
		{".org", ".org expects 1 operand"},
		{".org \"x\"", "cannot be used in an expression"},
		{".equ X", ".equ expects 2 operands (name, value)"},
		{".equ 5, 3", ".equ expects a name"},
		{".equ X, nothing", "undefined symbol 'nothing'"},
		{".equ X, 1\n.equ X, 2", "already defined"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
		})
	}
}

// A data value that cannot be computed is an error, never a silent 0
func TestDataDirectiveErrors(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{".word 5 % 0", "modulo by zero"},
		{".half 1 / 0", "division by zero"},
		{".byte undefined_name", "undefined symbol 'undefined_name'"},
		{".word 1 << 64", "shift amount"},
		{".word \"text\"", "cannot be used in an expression"},
		{".global nowhere\n.word nowhere", "undefined symbol 'nowhere'"},
		{".global nowhere\naddi a0, a0, nowhere", "undefined symbol 'nowhere'"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
		})
	}
}

// An expression that cannot be computed is an error, never a silent 0
func TestExpressionErrors(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"addi a0, a0, 5 % 0", "modulo by zero"},
		{"beq a0, a1, 8 % 0", "modulo by zero"},
		{"addi a0, a0, 1 << -1", "shift amount"},
		{"beq a0, a1, 1 >> 64", "shift amount"},
		{"addi a0, a0, \"x\"", "cannot be used in an expression"},
		{"beq a0, a1, \"x\"", "cannot be used in an expression"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
		})
	}
}

// jal label is jal ra, label (RISC-V standard one-operand form)
func TestJalEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		name string
		src  string
		want []byte
	}{
		// 0x00: nop, 0x04: jal, 0x08: nop, 0x0C: target
		{"one operand forward", "nop\njal target\nnop\ntarget: nop",
			[]byte{0x13, 0, 0, 0, 0xef, 0x00, 0x80, 0x00, 0x13, 0, 0, 0, 0x13, 0, 0, 0}}, // jal ra, +8 = 0x008000EF
		{"one operand same as jal ra", "nop\njal ra, target\nnop\ntarget: nop",
			[]byte{0x13, 0, 0, 0, 0xef, 0x00, 0x80, 0x00, 0x13, 0, 0, 0, 0x13, 0, 0, 0}},
		{"one operand backward", "target: nop\njal target",
			[]byte{0x13, 0, 0, 0, 0xef, 0xf0, 0xdf, 0xff}}, // jal ra, -4 = 0xFFDFF0EF
		{"two operands rd x0", "jal x0, target\ntarget: nop",
			[]byte{0x6f, 0x00, 0x40, 0x00, 0x13, 0, 0, 0}}, // jal zero, +4 = 0x0040006F
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("% x, want % x", data, tt.want)
			}
		})
	}
}

// jal takes 1 or 2 operands
func TestJalOperandCount(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	for _, src := range []string{"jal", "jal ra, target, target"} {
		t.Run(src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+src+"\ntarget: nop\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, "jal expects 1 or 2 operands") {
				t.Errorf("expected 'jal expects 1 or 2 operands' in output, got:\n%s", out)
			}
		})
	}
}

// Zbb/Zbs immediate shifts: the third operand is a shift amount (0..31), not a register
func TestShiftImmediateEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"rori a0, a1, 7", []byte{0x13, 0xd5, 0x75, 0x60}},   // 0x6075D513
		{"rori a0, a1, 31", []byte{0x13, 0xd5, 0xf5, 0x61}},  // 0x61F5D513
		{"bseti t3, t4, 5", []byte{0x13, 0x9e, 0x5e, 0x28}},  // 0x285E9E13
		{"bclri a2, a3, 10", []byte{0x13, 0x96, 0xa6, 0x48}}, // 0x48A69613
		{"binvi a7, s0, 15", []byte{0x93, 0x18, 0xf4, 0x68}}, // 0x68F41893
		{"bexti s4, s5, 20", []byte{0x13, 0xda, 0x4a, 0x49}}, // 0x494ADA13
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// A shift amount outside 0..31, or a register in its place, is an error
func TestShiftImmediateInvalid(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want string
	}{
		{"rori a0, a1, 32", "out of range"},
		{"bseti a0, a1, -1", "out of range"},
		{"slli a0, a1, 32", "out of range"},
		{"binvi a0, a1, a2", "shift amount"},
		{"srai a0, a1, t0", "shift amount"},
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, tt.want) {
				t.Errorf("expected %q in output, got:\n%s", tt.want, out)
			}
		})
	}
}

// Zba and the rest of Zbb: words checked against the RISC-V bitmanip spec
func TestZbaZbbEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"sh1add a0, a1, a2", []byte{0x33, 0xa5, 0xc5, 0x20}}, // 0x20C5A533
		{"sh2add a0, a1, a2", []byte{0x33, 0xc5, 0xc5, 0x20}}, // 0x20C5C533
		{"sh3add a0, a1, a2", []byte{0x33, 0xe5, 0xc5, 0x20}}, // 0x20C5E533
		{"andn a0, a1, a2", []byte{0x33, 0xf5, 0xc5, 0x40}},   // 0x40C5F533
		{"orn a0, a1, a2", []byte{0x33, 0xe5, 0xc5, 0x40}},    // 0x40C5E533
		{"xnor a0, a1, a2", []byte{0x33, 0xc5, 0xc5, 0x40}},   // 0x40C5C533
		{"orc.b a0, a1", []byte{0x13, 0xd5, 0x75, 0x28}},      // 0x2875D513
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// zext.h rd, rs1 is pack rd, rs1, x0; pack keeps its three operands
func TestZextHAndPackEncoding(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	tests := []struct {
		src  string
		want []byte
	}{
		{"zext.h a0, a1", []byte{0x33, 0xc5, 0x05, 0x08}},    // 0x0805C533
		{"pack a0, a1, x0", []byte{0x33, 0xc5, 0x05, 0x08}},  // same word
		{"pack a0, a1, a2", []byte{0x33, 0xc5, 0xc5, 0x08}},  // 0x08C5C533
		{"packh a0, a1, a2", []byte{0x33, 0xf5, 0xc5, 0x08}}, // 0x08C5F533
	}
	for _, tt := range tests {
		t.Run(tt.src, func(t *testing.T) {
			data, out, err := assembleSource(t, n32asm, ".rom\n"+tt.src+"\n", "rom")
			if err != nil {
				t.Fatalf("assembling failed: %v\n%s", err, out)
			}
			if !bytes.Equal(data, tt.want) {
				t.Errorf("%s = % x, want % x", tt.src, data, tt.want)
			}
		})
	}
}

// Unary instructions (zext.h, clz, ...) take exactly rd and rs1
func TestUnaryOperandCount(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	for _, src := range []string{"zext.h a0, a1, a2", "clz a0, a1, a2", "rev8 a0", "sext.b a0, a1, a2", "orc.b a0, a1, a2"} {
		t.Run(src, func(t *testing.T) {
			_, out, err := assembleSource(t, n32asm, ".rom\n"+src+"\n", "rom")
			if err == nil {
				t.Fatalf("expected an error, assembled fine")
			}
			if !strings.Contains(out, "expects 2 operands (rd, rs1)") {
				t.Errorf("expected 'expects 2 operands (rd, rs1)' in output, got:\n%s", out)
			}
		})
	}
}

func TestCharLiteralImmediates(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	src := ".text\n" +
		"addi t5, t4, '0'\n" +
		"addi a0, a0, 'A' - 10\n" +
		"li a0, 'A'\n" +
		".byte 'Z', 0, 0, 0\n"
	data, out, err := assembleSource(t, n32asm, src, "rscv")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{
		0x13, 0x8f, 0x0e, 0x03, // addi t5, t4, 48
		0x13, 0x05, 0x75, 0x03, // addi a0, a0, 55
		0x13, 0x05, 0x10, 0x04, // addi a0, x0, 65 (li fits in one instruction)
		0x5a, 0x00, 0x00, 0x00, // .byte 'Z'
	}
	if !bytes.Equal(data, want) {
		t.Errorf("char literals = % x, want % x", data, want)
	}
}

// GNU-style split pair: %pcrel_lo references the label of the auipc,
// which does not have to be the immediately preceding instruction.
func TestPCRelLoSplitPair(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	src := ".rom\n" +
		"here: auipc t0, %pcrel_hi(target)\n" + // 0x00
		"nop\n" + // 0x04
		"addi t0, t0, %pcrel_lo(here)\n" + // 0x08
		"lw t1, %pcrel_lo(here)(t0)\n" + // 0x0c
		"nop\n" + // 0x10
		"target: nop\n" // 0x14
	data, out, err := assembleSource(t, n32asm, src, "rom")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{
		0x97, 0x02, 0x00, 0x00, // auipc t0, 0
		0x13, 0x00, 0x00, 0x00, // nop
		0x93, 0x82, 0x42, 0x01, // addi t0, t0, 20
		0x03, 0xa3, 0x42, 0x01, // lw   t1, 20(t0)
		0x13, 0x00, 0x00, 0x00, // nop
		0x13, 0x00, 0x00, 0x00, // target: nop
	}
	if !bytes.Equal(data, want) {
		t.Errorf("split pair = % x, want % x", data, want)
	}
}

// la to a function whose first instruction is itself an auipc (call):
// the adjacent pair must win over the "label of an auipc" interpretation.
func TestPCRelLoTargetStartsWithAuipc(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	// func2 - func (12) differs from func - la (8), so a wrong pairing shows
	src := ".rom\nla t0, func\nfunc: call func2\nnop\nfunc2: nop\n"
	data, out, err := assembleSource(t, n32asm, src, "rom")
	if err != nil {
		t.Fatalf("assembling failed: %v\n%s", err, out)
	}
	want := []byte{
		0x97, 0x02, 0x00, 0x00, // auipc t0, 0
		0x93, 0x82, 0x82, 0x00, // addi  t0, t0, 8  (0x00 + 8 = func)
		0x97, 0x00, 0x00, 0x00, // func: auipc ra, 0
		0xe7, 0x80, 0xc0, 0x00, // jalr  ra, ra, 12 (0x08 + 12 = func2)
		0x13, 0x00, 0x00, 0x00, // nop
		0x13, 0x00, 0x00, 0x00, // func2: nop
	}
	if !bytes.Equal(data, want) {
		t.Errorf("la/call = % x, want % x", data, want)
	}
}

// %pcrel_lo(sym) without an adjacent matching auipc, where sym is not an
// auipc label, cannot be resolved and must be an error.
func TestPCRelLoUnpairedIsAnError(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	src := ".rom\nauipc t0, %pcrel_hi(target)\nnop\naddi t0, t0, %pcrel_lo(target)\ntarget: nop\n"
	_, out, err := assembleSource(t, n32asm, src, "rom")
	if err == nil {
		t.Fatalf("expected an error for an unpaired %%pcrel_lo, assembled fine:\n%s", out)
	}
	if !strings.Contains(out, "%pcrel_lo") {
		t.Errorf("expected a %%pcrel_lo error, got:\n%s", out)
	}
}

func TestUnknownFormatCreatesNoFile(t *testing.T) {
	n32asm := buildN32asm(t)
	defer os.Remove(n32asm)

	dir := t.TempDir()
	input := filepath.Join(dir, "in.s")
	output := filepath.Join(dir, "out.xyz")
	if err := os.WriteFile(input, []byte(".text\nnop\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	out, err := exec.Command(n32asm, input, "-f", "xyz", "-o", output).CombinedOutput()
	if err == nil {
		t.Fatalf("expected n32asm to fail on an unknown format, it succeeded:\n%s", out)
	}
	if !strings.Contains(string(out), "unknown output format") {
		t.Errorf("expected 'unknown output format' in output, got:\n%s", out)
	}
	if _, statErr := os.Stat(output); !os.IsNotExist(statErr) {
		t.Errorf("output file %s should not have been created", output)
	}
}
