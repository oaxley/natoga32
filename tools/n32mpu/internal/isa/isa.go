// Package isa is the MPU instruction set (docs/console/mpu/isa.md): register
// numbers, the opcode table, the encoding, the decoder and the disassembler.
//
// Decode is a mirror of core/console/src/core/mpu/mpu_decode.cpp: a word is
// legal here exactly when it is legal for the emulator. The shared vectors
// (tests/data/mpu_encoding_vectors.txt) check that both agree.
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package isa

import (
	"fmt"
	"strings"
)

// register numbers (isa.md "Registers")
const (
	RegF0    = 0
	RegI0    = 16
	RegR0    = 24
	RegN0    = 32
	RegM0    = 40
	RegIn0   = 48
	RegOut0  = 56
	RegCount = 64
)

// opcodes
const (
	OpFADD = 0x01 + iota
	OpFSUB
	OpFMUL
	OpFMAC
	OpFMSC
	OpFNEG
	OpFABS
	OpFMOV
	OpFCLR
	OpFMIN
	OpFMAX
	OpFFLOOR
	OpFFRAC
	OpFCMP
	OpFTST
)

const (
	OpFCVT_X32 = 0x10 + iota
	OpFCVT_X16
	OpFPACK
	OpFCVT_F32
	OpFCVT_F16
	OpFCVT_F16H
)

const (
	OpFDIV = 0x18 + iota
	OpFRCP
	OpFSQRT
	OpFRSQRT
	OpFSIN
	OpFCOS
)

const (
	OpADD = 0x20 + iota
	OpSUB
	OpAND
	OpOR
	OpXOR
	OpSLL
	OpSRL
	OpSRA
	OpMUL
	OpCMP
	OpMOV
)

const (
	OpADDI = 0x30 + iota
	OpSUBI
	OpANDI
	OpORI
	OpXORI
	OpSLLI
	OpSRLI
	OpSRAI
	OpMULI
	OpCMPI
	OpLI
)

const (
	OpMOVE = 0x40 + iota
	OpLOAD_X
	OpSTORE_X
	OpLOAD_Y
	OpSTORE_Y
)

const (
	OpNOP = 0x50 + iota
	OpHALT
	OpSIGNAL
	OpWAIT
	OpJMP
	OpJMP_R
	OpJCC
	OpJSR
	OpRTS
	OpDO
	OpDO_I
	OpENDDO
	OpREP
	OpREP_I
)

// jcc conditions (d field), in order: jeq, jne, jlt, jge, jle, jgt, jun, jor
var CondNames = [...]string{"jeq", "jne", "jlt", "jge", "jle", "jgt", "jun", "jor"}

// CondCount is the number of jcc conditions; 8 to 63 are illegal
const CondCount = len(CondNames)

// addressing modes of a move field
const (
	ModePlain = iota // (rk)
	ModeInc          // (rk)+
	ModeDec          // (rk)-
	ModeAddN         // (rk)+nk
	ModeSubN         // (rk)-nk
	ModeCount
)

// MaxP is the last P word address; MaxXY the last X or Y word address
const (
	MaxP  = 4095
	MaxXY = 16383
)

// Class is what a register field may hold
type Class uint8

const (
	CNone Class = iota // unused: must be 0
	CF                 // f0-f15
	CI                 // i0-i7
	CR                 // r0-r7
	CD                 // f or i (0-23)
	CAW                // any register the MPU may write (not in0-in7)
	CAR                // any register the MPU may read (not out0-out7)
	CN31               // fraction bits 0-31
	CN15               // fraction bits 0-15
	CCond              // jcc condition 0-7
)

// Format of an instruction word
type Format uint8

const (
	FIllegal Format = iota
	FR
	FL
)

// OpInfo describes one opcode (mpu_decode.cpp makeTable)
type OpInfo struct {
	Name    string // mnemonic ("" for jcc: the condition names it)
	Format  Format
	D, A, B Class // B: R format only
	Moves   bool  // R format: parallel moves allowed
	WritesD bool
	Imm     bool // L format: imm used
	Aux     bool // L format: aux holds the end of a do
	Cycles  int
}

func r(name string, d, a, b Class, moves, writesD bool, cycles int) OpInfo {
	return OpInfo{Name: name, Format: FR, D: d, A: a, B: b, Moves: moves, WritesD: writesD, Cycles: cycles}
}

func l(name string, d, a Class, imm, writesD, aux bool) OpInfo {
	return OpInfo{Name: name, Format: FL, D: d, A: a, Imm: imm, WritesD: writesD, Aux: aux, Cycles: 1}
}

// Table is indexed by opcode; Format FIllegal for an unknown opcode
var Table = makeTable()

func makeTable() [256]OpInfo {
	var t [256]OpInfo

	// float ALU: 1 cycle, moves
	for op, name := range map[int]string{OpFADD: "fadd", OpFSUB: "fsub", OpFMUL: "fmul", OpFMAC: "fmac",
		OpFMSC: "fmsc", OpFMIN: "fmin", OpFMAX: "fmax"} {
		t[op] = r(name, CF, CF, CF, true, true, 1)
	}
	for op, name := range map[int]string{OpFNEG: "fneg", OpFABS: "fabs", OpFMOV: "fmov", OpFFLOOR: "ffloor",
		OpFFRAC: "ffrac"} {
		t[op] = r(name, CF, CF, CNone, true, true, 1)
	}
	t[OpFCLR] = r("fclr", CF, CNone, CNone, true, true, 1)
	t[OpFCMP] = r("fcmp", CNone, CF, CF, true, false, 1)
	t[OpFTST] = r("ftst", CNone, CF, CNone, true, false, 1)

	// conversions
	t[OpFCVT_X32] = r("fcvt.x32", CF, CF, CN31, true, true, 1)
	t[OpFCVT_X16] = r("fcvt.x16", CF, CF, CN15, true, true, 1)
	t[OpFPACK] = r("fpack", CF, CF, CF, true, true, 1)
	t[OpFCVT_F32] = r("fcvt.f32", CF, CF, CN31, true, true, 1)
	t[OpFCVT_F16] = r("fcvt.f16", CF, CF, CN15, true, true, 1)
	t[OpFCVT_F16H] = r("fcvt.f16h", CF, CF, CN15, true, true, 1)

	// special functions: no moves
	t[OpFDIV] = r("fdiv", CF, CF, CF, false, true, 6)
	t[OpFRCP] = r("frcp", CF, CF, CNone, false, true, 4)
	t[OpFSQRT] = r("fsqrt", CF, CF, CNone, false, true, 6)
	t[OpFRSQRT] = r("frsqrt", CF, CF, CNone, false, true, 8)
	t[OpFSIN] = r("fsin", CF, CF, CNone, false, true, 2)
	t[OpFCOS] = r("fcos", CF, CF, CNone, false, true, 2)

	// integer unit
	intNames := []string{"add", "sub", "and", "or", "xor", "sll", "srl", "sra", "mul"}
	for i, name := range intNames {
		t[OpADD+i] = r(name, CI, CI, CI, true, true, 1)
		t[OpADDI+i] = l(name, CI, CI, true, true, false)
	}
	t[OpCMP] = r("cmp", CNone, CI, CI, true, false, 1)
	t[OpCMPI] = l("cmp", CNone, CI, true, false, false)
	t[OpMOV] = r("mov", CAW, CAR, CNone, true, true, 1)
	t[OpLI] = l("li", CAW, CNone, true, true, false)

	// moves
	t[OpMOVE] = r("move", CNone, CNone, CNone, true, false, 1)
	t[OpLOAD_X] = l("move", CD, CNone, true, true, false)
	t[OpSTORE_X] = l("move", CD, CNone, true, false, false)
	t[OpLOAD_Y] = l("move", CD, CNone, true, true, false)
	t[OpSTORE_Y] = l("move", CD, CNone, true, false, false)

	// flow and control
	t[OpNOP] = l("nop", CNone, CNone, false, false, false)
	t[OpHALT] = l("halt", CNone, CNone, false, false, false)
	t[OpSIGNAL] = l("signal", CNone, CNone, false, false, false)
	t[OpWAIT] = l("wait", CNone, CNone, false, false, false)
	t[OpJMP] = l("jmp", CNone, CNone, true, false, false)
	t[OpJMP_R] = l("jmp", CNone, CR, false, false, false)
	t[OpJCC] = l("", CCond, CNone, true, false, false)
	t[OpJSR] = l("jsr", CNone, CNone, true, false, false)
	t[OpRTS] = l("rts", CNone, CNone, false, false, false)
	t[OpDO] = l("do", CNone, CNone, true, false, true)
	t[OpDO_I] = l("do", CNone, CI, false, false, true)
	t[OpENDDO] = l("enddo", CNone, CNone, false, false, false)
	t[OpREP] = l("rep", CNone, CNone, true, false, false)
	t[OpREP_I] = l("rep", CNone, CI, false, false, false)
	return t
}

// IsFlowAfterRep: the flow instructions (halt to rep ik) are illegal after rep
func IsFlowAfterRep(op uint8) bool { return op >= OpHALT && op <= OpREP_I }

// IsFlowEndOfLoop: jumps, jsr, rts, do, rep and enddo cannot end a do body
func IsFlowEndOfLoop(op uint8) bool { return op >= OpJMP && op <= OpREP_I }

var regPrefixes = []struct {
	name  string
	base  int
	count int
}{
	{"f", RegF0, 16}, {"i", RegI0, 8}, {"r", RegR0, 8}, {"n", RegN0, 8}, {"m", RegM0, 8},
	{"in", RegIn0, 8}, {"out", RegOut0, 8},
}

// RegName returns the name of register n (0-63)
func RegName(n int) string {
	for i := len(regPrefixes) - 1; i >= 0; i-- {
		p := regPrefixes[i]
		if n >= p.base && n < p.base+p.count {
			return fmt.Sprintf("%s%d", p.name, n-p.base)
		}
	}
	return fmt.Sprintf("?%d", n)
}

var regNumbers = func() map[string]int {
	m := make(map[string]int, RegCount)
	for n := 0; n < RegCount; n++ {
		m[RegName(n)] = n
	}
	return m
}()

// ParseReg returns the number of a register name (case-insensitive)
func ParseReg(name string) (int, bool) {
	n, ok := regNumbers[strings.ToLower(name)]
	return n, ok
}

// Fits tells whether v is a legal value of a field of class c
func Fits(c Class, v int) bool {
	switch c {
	case CNone:
		return v == 0
	case CF:
		return v >= 0 && v < RegI0
	case CI:
		return v >= RegI0 && v < RegR0
	case CR:
		return v >= RegR0 && v < RegN0
	case CD:
		return v >= 0 && v < RegR0
	case CAW:
		return (v >= 0 && v < RegIn0) || (v >= RegOut0 && v < RegCount)
	case CAR:
		return v >= 0 && v < RegOut0
	case CN31:
		return v >= 0 && v <= 31
	case CN15:
		return v >= 0 && v <= 15
	case CCond:
		return v >= 0 && v < CondCount
	}
	return false
}

// ClassName names a class for error messages
func ClassName(c Class) string {
	return [...]string{"none (0)", "f0-f15", "i0-i7", "r0-r7", "f0-f15 or i0-i7",
		"a register the MPU may write (not in0-in7)", "a register the MPU may read (not out0-out7)",
		"0-31", "0-15", "a condition 0-7"}[c]
}
