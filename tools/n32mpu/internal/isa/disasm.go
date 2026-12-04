// Disassembler: the text of a decoded word, in the syntax of isa.md
// ("Assembly syntax"). n32mpu assembles that text back to the same word.
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package isa

import (
	"fmt"
	"math"
	"strconv"
	"strings"
)

// MoveText returns "source, destination" of a parallel move on memory mem ('x' or 'y')
func MoveText(mem byte, m Move) string {
	rk := fmt.Sprintf("r%d", m.Rk)
	var addr string
	switch m.Mode {
	case ModePlain:
		addr = "(" + rk + ")"
	case ModeInc:
		addr = "(" + rk + ")+"
	case ModeDec:
		addr = "(" + rk + ")-"
	case ModeAddN:
		addr = fmt.Sprintf("(%s)+n%d", rk, m.Rk)
	case ModeSubN:
		addr = fmt.Sprintf("(%s)-n%d", rk, m.Rk)
	}
	ea := string(mem) + ":" + addr
	reg := RegName(int(m.Reg))
	if m.Store {
		return reg + ", " + ea
	}
	return ea + ", " + reg
}

// FloatText writes the binary32 bits as a float literal that reads back to the
// same bits; false for NaN and infinities, which have no literal
func FloatText(bits uint32) (string, bool) {
	f := math.Float32frombits(bits)
	if math.IsNaN(float64(f)) || math.IsInf(float64(f), 0) {
		return "", false
	}
	s := strconv.FormatFloat(float64(f), 'g', -1, 32)
	if !strings.ContainsAny(s, ".e") {
		s += ".0" // "1" would be the integer 1
	}
	return s, true
}

// Disasm returns the text of a word, or an error for an illegal word
func Disasm(word uint64) (string, error) {
	in, err := Decode(word)
	if err != nil {
		return "", err
	}
	info := &Table[in.Op]
	reg := func(n uint8) string { return RegName(int(n)) }
	signed := func(v uint32) string { return strconv.FormatInt(int64(int32(v)), 10) }

	var ops []string
	name := info.Name
	switch {
	case in.Op == OpJCC:
		name = CondNames[in.D]
		ops = []string{fmt.Sprint(in.Imm)}
	case in.Op == OpLI:
		v := signed(in.Imm)
		if in.D < RegI0 {
			if s, ok := FloatText(in.Imm); ok {
				v = s
			} else {
				v = fmt.Sprintf("0x%08X", in.Imm)
			}
		}
		ops = []string{reg(in.D), v}
	case in.Op == OpLOAD_X || in.Op == OpLOAD_Y:
		mem := map[uint8]string{OpLOAD_X: "x:", OpLOAD_Y: "y:"}[in.Op]
		ops = []string{mem + fmt.Sprint(in.Imm), reg(in.D)}
	case in.Op == OpSTORE_X || in.Op == OpSTORE_Y:
		mem := map[uint8]string{OpSTORE_X: "x:", OpSTORE_Y: "y:"}[in.Op]
		ops = []string{reg(in.D), mem + fmt.Sprint(in.Imm)}
	case in.Op == OpDO:
		ops = []string{fmt.Sprint(in.Imm), fmt.Sprint(in.Aux)}
	case in.Op == OpDO_I:
		ops = []string{reg(in.A), fmt.Sprint(in.Aux)}
	case info.Format == FL:
		for _, f := range []struct {
			c Class
			v uint8
		}{{info.D, in.D}, {info.A, in.A}} {
			if f.c != CNone {
				ops = append(ops, reg(f.v))
			}
		}
		if info.Imm {
			if in.Op >= OpADDI && in.Op <= OpCMPI {
				ops = append(ops, signed(in.Imm))
			} else {
				ops = append(ops, fmt.Sprint(in.Imm))
			}
		}
	default: // format R
		if info.D != CNone {
			ops = append(ops, reg(in.D))
		}
		if info.A != CNone {
			ops = append(ops, reg(in.A))
		}
		switch info.B {
		case CNone:
		case CN31, CN15:
			ops = append(ops, fmt.Sprint(in.B))
		default:
			ops = append(ops, reg(in.B))
		}
	}

	// operands, then the moves two spaces apart ("move" alone: one space)
	parts := []string{}
	if len(ops) > 0 {
		parts = append(parts, strings.Join(ops, ", "))
	}
	if in.X.Valid {
		parts = append(parts, MoveText('x', in.X))
	}
	if in.Y.Valid {
		parts = append(parts, MoveText('y', in.Y))
	}
	if len(parts) == 0 {
		return name, nil
	}
	return name + " " + strings.Join(parts, "  "), nil
}
