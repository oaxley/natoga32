// Encoding of one instruction statement
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package asm

import (
	"github.com/natoga32/n32mpu/internal/isa"
)

// operand shapes of the R and L instructions, by mnemonic
type shape int

const (
	shDAB    shape = iota // d, a, b registers
	shDA                  // d, a
	shD                   // d
	shAB                  // a, b (fcmp)
	shA                   // a (ftst)
	shDAN                 // d, a, n (fcvt)
	shInt                 // d, a, b or imm (add ...)
	shCmp                 // a, b or imm
	shNone                // no operand
	shTarget              // P address (jsr, jcc)
	shJmp                 // P address or rk
	shDo                  // count or ik, end
	shRep                 // count or ik
)

type mnemonic struct {
	op  uint8 // R / register / address form
	alt uint8 // L / immediate / register form (shInt, shCmp, shJmp, shDo, shRep)
	sh  shape
	d   uint8 // jcc condition
}

var mnemonics = func() map[string]mnemonic {
	m := map[string]mnemonic{
		"fneg": {op: isa.OpFNEG, sh: shDA}, "fabs": {op: isa.OpFABS, sh: shDA}, "fmov": {op: isa.OpFMOV, sh: shDA},
		"ffloor": {op: isa.OpFFLOOR, sh: shDA}, "ffrac": {op: isa.OpFFRAC, sh: shDA},
		"frcp": {op: isa.OpFRCP, sh: shDA}, "fsqrt": {op: isa.OpFSQRT, sh: shDA},
		"frsqrt": {op: isa.OpFRSQRT, sh: shDA}, "fsin": {op: isa.OpFSIN, sh: shDA}, "fcos": {op: isa.OpFCOS, sh: shDA},
		"mov":  {op: isa.OpMOV, sh: shDA},
		"fclr": {op: isa.OpFCLR, sh: shD},
		"fcmp": {op: isa.OpFCMP, sh: shAB}, "ftst": {op: isa.OpFTST, sh: shA},
		"fcvt.x32": {op: isa.OpFCVT_X32, sh: shDAN}, "fcvt.x16": {op: isa.OpFCVT_X16, sh: shDAN},
		"fcvt.f32": {op: isa.OpFCVT_F32, sh: shDAN}, "fcvt.f16": {op: isa.OpFCVT_F16, sh: shDAN},
		"fcvt.f16h": {op: isa.OpFCVT_F16H, sh: shDAN},
		"cmp":       {op: isa.OpCMP, alt: isa.OpCMPI, sh: shCmp},
		"nop":       {op: isa.OpNOP, sh: shNone}, "halt": {op: isa.OpHALT, sh: shNone},
		"signal": {op: isa.OpSIGNAL, sh: shNone}, "wait": {op: isa.OpWAIT, sh: shNone},
		"rts": {op: isa.OpRTS, sh: shNone}, "enddo": {op: isa.OpENDDO, sh: shNone},
		"jsr": {op: isa.OpJSR, sh: shTarget},
		"jmp": {op: isa.OpJMP, alt: isa.OpJMP_R, sh: shJmp},
		"do":  {op: isa.OpDO, alt: isa.OpDO_I, sh: shDo},
		"rep": {op: isa.OpREP, alt: isa.OpREP_I, sh: shRep},
	}
	for _, op := range []uint8{isa.OpFADD, isa.OpFSUB, isa.OpFMUL, isa.OpFMAC, isa.OpFMSC, isa.OpFMIN,
		isa.OpFMAX, isa.OpFPACK, isa.OpFDIV} {
		m[isa.Table[op].Name] = mnemonic{op: op, sh: shDAB}
	}
	for i := uint8(0); i < isa.OpCMP-isa.OpADD; i++ {
		m[isa.Table[isa.OpADD+i].Name] = mnemonic{op: isa.OpADD + i, alt: isa.OpADDI + i, sh: shInt}
	}
	for d, name := range isa.CondNames {
		m[name] = mnemonic{op: isa.OpJCC, sh: shTarget, d: uint8(d)}
	}
	return m
}()

// operandCount is the number of operands of a shape (moves come after them)
var operandCount = map[shape]int{shDAB: 3, shDA: 2, shD: 1, shAB: 2, shA: 1, shDAN: 3, shInt: 3, shCmp: 2,
	shNone: 0, shTarget: 1, shJmp: 1, shDo: 2, shRep: 1}

func (a *assembler) reg(it item) (uint8, error) {
	if it.kind != itemReg {
		return 0, errorAt(it.loc, "expected a register")
	}
	return uint8(it.reg), nil
}

// value evaluates an expression operand
func (a *assembler) value(it item, what string) (int64, error) {
	if it.kind == itemFloat {
		return 0, errorAt(it.loc, "expected %s: a float literal is only for li to f0-f15 and .float", what)
	}
	if it.kind != itemExpr {
		return 0, errorAt(it.loc, "expected %s", what)
	}
	return a.eval(it.expr)
}

// pAddr evaluates a P address (jump target, do end)
func (a *assembler) pAddr(it item, what string) (int64, error) {
	v, err := a.value(it, what)
	if err != nil {
		return 0, err
	}
	if v < 0 || v > isa.MaxP {
		return 0, errorAt(it.loc, "%s %d is outside P (0 to %d)", what, v, isa.MaxP)
	}
	return v, nil
}

// count evaluates a do / rep count: 0 to 2^32 - 1
func (a *assembler) count(it item) (uint32, error) {
	v, err := a.value(it, "a count or an i register")
	if err != nil {
		return 0, err
	}
	if v < 0 || v > 0xFFFF_FFFF {
		return 0, errorAt(it.loc, "count %d is outside 0 to 4294967295", v)
	}
	return uint32(v), nil
}

// moveOf turns a pair of items into a parallel move
func (a *assembler) moveOf(src, dst item) (byte, isa.Move, error) {
	mem, reg, store := src, dst, false
	if src.kind != itemMem {
		mem, reg, store = dst, src, true
	}
	if mem.kind != itemMem || reg.kind != itemReg {
		return 0, isa.Move{}, errorAt(src.loc, "a parallel move is 'x:(rk)..., register' or 'register, y:(rk)...'")
	}
	if !mem.indirect {
		return 0, isa.Move{}, errorAt(mem.loc, "a parallel move uses an address register: %c:(rk)", mem.mem)
	}
	if reg.reg >= isa.RegR0 {
		return 0, isa.Move{}, errorAt(reg.loc, "a move reaches f0-f15 or i0-i7, not %s", isa.RegName(reg.reg))
	}
	return mem.mem, isa.Move{Valid: true, Store: store, Reg: uint8(reg.reg), Rk: uint8(mem.rk), Mode: uint8(mem.mode)}, nil
}

// encode encodes an instruction at the current P address
func (a *assembler) encode(s stmt) (uint64, error) {
	pc := a.addr[MemP]
	in, err := a.build(s, pc)
	if err != nil {
		return 0, err
	}
	w := isa.Encode(in)
	if _, err := isa.Decode(w); err != nil {
		return 0, errorAt(s.loc, "%s: %v", s.name, err)
	}
	a.pwords[pc] = pword{loc: s.loc, op: in.Op}
	switch in.Op {
	case isa.OpREP, isa.OpREP_I:
		a.reps = append(a.reps, pc)
	case isa.OpDO, isa.OpDO_I:
		a.do = append(a.do, doEnd{loc: s.loc, end: int(in.Aux)})
	}
	return w, nil
}

func (a *assembler) build(s stmt, pc int) (isa.Instr, error) {
	var in isa.Instr
	if s.name == "move" {
		return a.buildMove(s)
	}
	if s.name == "li" {
		return a.buildLi(s)
	}
	mn, ok := mnemonics[s.name]
	if !ok {
		return in, errorAt(s.loc, "unknown instruction %s", s.name)
	}
	n := operandCount[mn.sh]
	if len(s.items) < n {
		return in, errorAt(s.loc, "%s expects %d operands, got %d", s.name, n, len(s.items))
	}
	ops, moves := s.items[:n], s.items[n:]
	in.Op = mn.op
	var err error
	regs := func(fields ...*uint8) error {
		for i, f := range fields {
			if *f, err = a.reg(ops[i]); err != nil {
				return err
			}
		}
		return nil
	}

	switch mn.sh {
	case shDAB:
		err = regs(&in.D, &in.A, &in.B)
	case shDA:
		err = regs(&in.D, &in.A)
	case shD:
		err = regs(&in.D)
	case shAB:
		err = regs(&in.A, &in.B)
	case shA:
		err = regs(&in.A)
	case shDAN:
		if err = regs(&in.D, &in.A); err == nil {
			var v int64
			if v, err = a.value(ops[2], "the fraction bits n"); err == nil {
				limit := int64(31)
				if isa.Table[in.Op].B == isa.CN15 {
					limit = 15
				}
				if v < 0 || v > limit {
					err = errorAt(ops[2].loc, "%s: n = %d is outside 0 to %d", s.name, v, limit)
				}
				in.B = uint8(v)
			}
		}
	case shInt, shCmp:
		last := ops[n-1]
		fields := []*uint8{&in.D, &in.A}
		if mn.sh == shCmp {
			fields = []*uint8{&in.A}
		}
		if err = regs(fields...); err != nil {
			break
		}
		if last.kind == itemReg {
			in.B = uint8(last.reg)
			break
		}
		in.Op = mn.alt
		var v int64
		if v, err = a.value(last, "an i register or an immediate"); err == nil {
			in.Imm, err = fit32(last.loc, v)
		}
	case shNone:
	case shTarget:
		in.D = mn.d
		var v int64
		v, err = a.pAddr(ops[0], "jump target")
		in.Imm = uint32(v)
	case shJmp:
		if ops[0].kind == itemReg {
			in.Op = mn.alt
			in.A = uint8(ops[0].reg)
			break
		}
		var v int64
		v, err = a.pAddr(ops[0], "jump target")
		in.Imm = uint32(v)
	case shDo, shRep:
		if ops[0].kind == itemReg {
			in.Op = mn.alt
			in.A = uint8(ops[0].reg)
		} else {
			in.Imm, err = a.count(ops[0])
		}
		if err == nil && mn.sh == shDo {
			var end int64
			if end, err = a.pAddr(ops[1], "do end"); err == nil {
				if end <= int64(pc)+1 {
					err = errorAt(ops[1].loc, "do end %d: the body (%d to %d) is empty", end, pc+1, end-1)
				}
				in.Aux = uint16(end)
			}
		}
	}
	if err != nil {
		return in, err
	}
	if err := a.moves(s, &in, moves); err != nil {
		return in, err
	}
	if in.Op != mn.op && mn.sh == shInt && len(moves) > 0 {
		return in, errorAt(s.loc, "%s with an immediate takes no parallel move", s.name)
	}
	return in, nil
}

// moves reads the parallel moves of an R instruction
func (a *assembler) moves(s stmt, in *isa.Instr, items []item) error {
	if len(items) == 0 {
		return nil
	}
	info := &isa.Table[in.Op]
	if info.Format != isa.FR || !info.Moves {
		return errorAt(items[0].loc, "%s takes no parallel move (or too many operands)", s.name)
	}
	if len(items)%2 != 0 {
		return errorAt(items[len(items)-1].loc, "a parallel move has two parts: source, destination")
	}
	for i := 0; i < len(items); i += 2 {
		mem, mv, err := a.moveOf(items[i], items[i+1])
		if err != nil {
			return err
		}
		field := &in.X
		if mem == 'y' {
			field = &in.Y
		}
		if field.Valid {
			return errorAt(items[i].loc, "two %c moves: at most one X move and one Y move", mem)
		}
		*field = mv
	}
	return nil
}

// buildMove: the moves alone (0x40), or one absolute load or store (0x41-0x44)
func (a *assembler) buildMove(s stmt) (isa.Instr, error) {
	in := isa.Instr{Op: isa.OpMOVE}
	for i, it := range s.items {
		if it.kind == itemMem && !it.indirect {
			if len(s.items) != 2 {
				return in, errorAt(it.loc, "a move with an absolute address is alone: move %c:addr, d or move d, %c:addr",
					it.mem, it.mem)
			}
			reg := s.items[1-i]
			if reg.kind != itemReg {
				return in, errorAt(reg.loc, "expected a register")
			}
			v, err := a.eval(it.expr)
			if err != nil {
				return in, err
			}
			if v < 0 || v > isa.MaxXY {
				return in, errorAt(it.loc, "%c address %d is outside 0 to %d", it.mem, v, isa.MaxXY)
			}
			load := i == 0
			in.Op = map[[2]bool]uint8{{true, true}: isa.OpLOAD_X, {true, false}: isa.OpSTORE_X,
				{false, true}: isa.OpLOAD_Y, {false, false}: isa.OpSTORE_Y}[[2]bool{it.mem == 'x', load}]
			in.D, in.Imm = uint8(reg.reg), uint32(v)
			return in, nil
		}
	}
	if len(s.items) == 0 {
		return in, errorAt(s.loc, "move expects one or two moves")
	}
	return in, a.moves(s, &in, s.items)
}

// buildLi: li d, value (a float literal only into f0-f15)
func (a *assembler) buildLi(s stmt) (isa.Instr, error) {
	in := isa.Instr{Op: isa.OpLI}
	if len(s.items) != 2 {
		return in, errorAt(s.loc, "li expects 2 operands, got %d", len(s.items))
	}
	d, err := a.reg(s.items[0])
	if err != nil {
		return in, err
	}
	in.D = d
	v := s.items[1]
	switch v.kind {
	case itemFloat:
		if d >= isa.RegI0 {
			return in, errorAt(v.loc, "a float literal goes into f0-f15, not %s", isa.RegName(int(d)))
		}
		in.Imm = v.bits
	case itemExpr:
		n, err := a.eval(v.expr)
		if err != nil {
			return in, err
		}
		if in.Imm, err = fit32(v.loc, n); err != nil {
			return in, err
		}
	default:
		return in, errorAt(v.loc, "li expects a value")
	}
	return in, nil
}
