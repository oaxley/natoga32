// Encoding and decoding of MPU words (isa.md "Encoding")
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package isa

import "fmt"

// Move is one parallel move field
type Move struct {
	Valid bool  // v: the move is present
	Store bool  // s: register to memory
	Reg   uint8 // data register (0-23)
	Rk    uint8 // address register r0-r7 (0-7)
	Mode  uint8
}

// Updates tells whether the move changes its rk
func (m Move) Updates() bool { return m.Valid && m.Mode != ModePlain }

// Instr is a decoded instruction
type Instr struct {
	Op   uint8
	D    uint8
	A    uint8
	B    uint8  // register, or the fraction bits n of a conversion
	Aux  uint16 // do: end address
	Imm  uint32
	X, Y Move // moves on X and Y memory (R format)
}

// EncodeMove returns the 16-bit field of a move (0 when absent)
func EncodeMove(m Move) uint16 {
	if !m.Valid {
		return 0
	}
	f := uint16(0x8000) | uint16(m.Reg&0x3F)<<8 | uint16(m.Rk&7)<<5 | uint16(m.Mode&7)<<2
	if m.Store {
		f |= 0x4000
	}
	return f
}

// EncodeR returns a format R word
func EncodeR(op, d, a, b uint8, x, y Move) uint64 {
	return uint64(op)<<56 | uint64(d&0x3F)<<50 | uint64(a&0x3F)<<44 | uint64(b&0x3F)<<38 |
		uint64(EncodeMove(x))<<16 | uint64(EncodeMove(y))
}

// EncodeL returns a format L word
func EncodeL(op, d, a uint8, aux uint16, imm uint32) uint64 {
	return uint64(op)<<56 | uint64(d&0x3F)<<50 | uint64(a&0x3F)<<44 | uint64(aux&0xFFF)<<32 | uint64(imm)
}

// Encode returns the word of an instruction (format from its opcode)
func Encode(in Instr) uint64 {
	if Table[in.Op].Format == FR {
		return EncodeR(in.Op, in.D, in.A, in.B, in.X, in.Y)
	}
	return EncodeL(in.Op, in.D, in.A, in.Aux, in.Imm)
}

func decodeMove(field uint16, m *Move) error {
	if field&0x8000 == 0 {
		if field != 0 {
			return fmt.Errorf("move field 0x%04X: v = 0 but the field is not 0", field)
		}
		return nil
	}
	m.Valid = true
	m.Store = field&0x4000 != 0
	m.Reg = uint8(field>>8) & 0x3F
	m.Rk = uint8(field>>5) & 7
	m.Mode = uint8(field>>2) & 7
	switch {
	case field&3 != 0:
		return fmt.Errorf("move field 0x%04X: bits 1-0 not 0", field)
	case m.Reg >= RegR0:
		return fmt.Errorf("move field 0x%04X: %s is not f0-f15 or i0-i7", field, RegName(int(m.Reg)))
	case m.Mode >= ModeCount:
		return fmt.Errorf("move field 0x%04X: mode %d is reserved", field, m.Mode)
	}
	return nil
}

func checkField(name string, c Class, v uint8) error {
	if Fits(c, int(v)) {
		return nil
	}
	if c == CNone {
		return fmt.Errorf("%s field is %d, must be 0", name, v)
	}
	what := RegName(int(v))
	if c == CN31 || c == CN15 || c == CCond {
		what = fmt.Sprint(v)
	}
	return fmt.Errorf("%s field: %s is not %s", name, what, ClassName(c))
}

// Decode decodes one P word. It checks every rule that the word alone
// decides, as the emulator does (mpu_decode.cpp); an illegal word returns
// an error that gives the reason.
func Decode(word uint64) (Instr, error) {
	var in Instr
	in.Op = uint8(word >> 56)
	in.D = uint8(word>>50) & 0x3F
	in.A = uint8(word>>44) & 0x3F

	info := &Table[in.Op]
	if info.Format == FIllegal {
		return in, fmt.Errorf("unknown opcode 0x%02X", in.Op)
	}
	if err := checkField("d", info.D, in.D); err != nil {
		return in, err
	}
	if err := checkField("a", info.A, in.A); err != nil {
		return in, err
	}

	// the registers this instruction writes: no register twice
	var written uint64
	write := func(reg uint8) error {
		bit := uint64(1) << reg
		if written&bit != 0 {
			return fmt.Errorf("%s written twice", RegName(int(reg)))
		}
		written |= bit
		return nil
	}
	if info.WritesD {
		if err := write(in.D); err != nil {
			return in, err
		}
	}

	if info.Format == FR {
		in.B = uint8(word>>38) & 0x3F
		if err := checkField("b", info.B, in.B); err != nil {
			return in, err
		}
		if (word>>32)&0x3F != 0 {
			return in, fmt.Errorf("bits 37-32 not 0")
		}
		xf, yf := uint16(word>>16), uint16(word)
		if !info.Moves {
			if xf != 0 || yf != 0 {
				return in, fmt.Errorf("%s takes no parallel move", info.Name)
			}
		} else {
			if err := decodeMove(xf, &in.X); err != nil {
				return in, fmt.Errorf("X %v", err)
			}
			if err := decodeMove(yf, &in.Y); err != nil {
				return in, fmt.Errorf("Y %v", err)
			}
			if in.Op == OpMOVE && !in.X.Valid && !in.Y.Valid {
				return in, fmt.Errorf("move without a move field")
			}
			if in.X.Valid && in.Y.Valid && (in.X.Rk > 3 || in.Y.Rk < 4) {
				return in, fmt.Errorf("two moves: X must use r0-r3 and Y r4-r7")
			}
			for _, m := range []Move{in.X, in.Y} {
				if !m.Valid {
					continue
				}
				if !m.Store {
					if err := write(m.Reg); err != nil {
						return in, err
					}
				}
				if m.Updates() {
					if err := write(RegR0 + m.Rk); err != nil {
						return in, err
					}
				}
			}
		}
	} else {
		in.Aux = uint16(word>>32) & 0xFFF
		in.Imm = uint32(word)
		if !info.Aux && in.Aux != 0 {
			return in, fmt.Errorf("aux field is %d, must be 0", in.Aux)
		}
		if !info.Imm && in.Imm != 0 {
			return in, fmt.Errorf("imm field is 0x%X, must be 0", in.Imm)
		}
	}
	return in, nil
}
