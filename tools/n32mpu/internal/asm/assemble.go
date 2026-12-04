// Layout, encoding and checks of an MPU program
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package asm

import (
	"fmt"
	"sort"

	"github.com/natoga32/n32asmlib/ast"
	"github.com/natoga32/n32asmlib/expr"
	"github.com/natoga32/n32asmlib/symbol"
	"github.com/natoga32/n32mpu/internal/isa"
)

// Memory is one of P, X, Y
type Memory int

const (
	MemP Memory = iota
	MemX
	MemY
	memCount
)

// Name returns "p", "x" or "y"
func (m Memory) Name() string { return [...]string{"p", "x", "y"}[m] }

// Words returns the number of words of the memory
func (m Memory) Words() int { return [...]int{isa.MaxP + 1, isa.MaxXY + 1, isa.MaxXY + 1}[m] }

// WordBytes returns the size of a word: 8 for P, 4 for X and Y
func (m Memory) WordBytes() int { return [...]int{8, 4, 4}[m] }

// DevOffset returns the DMA channel 2 device offset of the memory (11 3.9)
func (m Memory) DevOffset() uint32 { return [...]uint32{0x0_0000, 0x1_0000, 0x2_0000}[m] }

// Image is the assembled program: the words of each memory, and which are set
type Image struct {
	Words [memCount][]uint64
	Used  [memCount][]bool
}

func newImage() *Image {
	img := &Image{}
	for m := MemP; m < memCount; m++ {
		img.Words[m] = make([]uint64, m.Words())
		img.Used[m] = make([]bool, m.Words())
	}
	return img
}

// Label is a label of the program
type Label struct {
	Name   string
	Mem    Memory
	Addr   int // word address
	Global bool
}

// Program is the result of Assemble
type Program struct {
	Image  *Image
	Labels []Label // sorted by name
}

// position of one P word, for the flow checks
type pword struct {
	loc ast.SourceLocation
	op  uint8
}

type assembler struct {
	stmts   []stmt
	symbols *symbol.Table
	emit    bool // final pass: encode and write the image
	img     *Image
	mem     Memory
	addr    [memCount]int
	labels  map[string]Memory
	globals []stmt
	pwords  map[int]pword
	do      []doEnd // do instructions: end checked once P is complete
	reps    []int   // addresses of rep instructions
}

type doEnd struct {
	loc ast.SourceLocation
	end int
}

// Assemble assembles the preprocessed tokens of a source
func Assemble(stmts []stmt) (*Program, error) {
	// layout: run pass 1 until the names no longer change (.equ, .org and
	// .space may use names defined below them, as in n32asm)
	limit := 4
	for _, s := range stmts {
		if s.kind == stmtDirective && (s.name == ".equ" || s.name == ".set" || s.name == ".org" || s.name == ".space") {
			limit++
		}
	}
	var prev *symbol.Table
	for pass := 1; ; pass++ {
		a := &assembler{stmts: stmts, symbols: symbol.New(), labels: map[string]Memory{}}
		a.symbols.StartLayout(prev)
		err := a.walk()
		if symbol.SameValues(a.symbols, prev) {
			a.symbols.EndLayout()
			if err != nil {
				return nil, err
			}
			return a.final()
		}
		if pass >= limit {
			if err != nil {
				return nil, err
			}
			return nil, fmt.Errorf("error: the layout does not settle: a name depends on itself")
		}
		prev = a.symbols
	}
}

// final runs the encoding pass with the settled names
func (a *assembler) final() (*Program, error) {
	a.emit = true
	a.img = newImage()
	a.addr = [memCount]int{}
	a.mem = MemP
	a.pwords = map[int]pword{}
	a.globals = nil
	if err := a.walk(); err != nil {
		return nil, err
	}
	if err := a.flowChecks(); err != nil {
		return nil, err
	}
	prog := &Program{Image: a.img}
	global := map[string]bool{}
	for _, g := range a.globals {
		for _, it := range g.items {
			id, ok := it.expr.(*ast.Identifier)
			if it.kind != itemExpr || !ok {
				return nil, errorAt(it.loc, ".global expects label names")
			}
			if _, ok := a.labels[id.Name]; !ok {
				return nil, errorAt(it.loc, ".global %s: no label of that name", id.Name)
			}
			global[id.Name] = true
		}
	}
	for name, mem := range a.labels {
		v, _ := a.symbols.Resolve(name)
		prog.Labels = append(prog.Labels, Label{Name: name, Mem: mem, Addr: int(v), Global: global[name]})
	}
	sort.Slice(prog.Labels, func(i, j int) bool { return prog.Labels[i].Name < prog.Labels[j].Name })
	return prog, nil
}

func (a *assembler) eval(e ast.Expression) (int64, error) {
	ev := &expr.Evaluator{Symbols: a.symbols, PC: int64(a.addr[a.mem])}
	return ev.Eval(e)
}

// define defines a label or a constant (layout passes only)
func (a *assembler) define(s stmt, name string, value int64, label bool) error {
	if reservedName(name) {
		return errorAt(s.loc, "'%s' is a register name: it cannot be a symbol", name)
	}
	if a.emit {
		return nil
	}
	var err error
	if label {
		err = a.symbols.DefineLabel(name, value, a.mem.Name(), s.loc.Line)
	} else {
		err = a.symbols.DefineConstant(name, value, s.loc.Line)
	}
	if err != nil {
		first := a.symbols.Lookup(name)
		where := fmt.Sprintf("line %d", first.Line)
		if first.File != "" && first.File != s.loc.Filename {
			where = fmt.Sprintf("%s:%d", first.File, first.Line)
		}
		return errorAt(s.loc, "symbol '%s' already defined at %s", name, where)
	}
	a.symbols.Lookup(name).File = s.loc.Filename
	if label {
		a.labels[name] = a.mem
	}
	return nil
}

// walk runs one pass over the statements. It returns the first error.
func (a *assembler) walk() error {
	var first error
	keep := func(err error) {
		if err != nil && first == nil {
			first = err
		}
	}
	for _, s := range a.stmts {
		switch s.kind {
		case stmtLabel:
			keep(a.define(s, s.name, int64(a.addr[a.mem]), true))
			if a.emit {
				a.labels[s.name] = a.mem
			}
		case stmtDirective:
			keep(a.directive(s))
		case stmtInstr:
			if a.mem != MemP {
				keep(errorAt(s.loc, "instruction %s in .%s: instructions go in .p", s.name, a.mem.Name()))
				continue
			}
			if a.emit {
				w, err := a.encode(s)
				if err != nil {
					keep(err)
				} else {
					keep(a.put(s.loc, w))
				}
			} else {
				a.addr[MemP]++
			}
		}
		if first != nil && a.emit {
			return first
		}
	}
	return first
}

// put writes one word at the current address of the current memory
func (a *assembler) put(loc ast.SourceLocation, w uint64) error {
	m, addr := a.mem, a.addr[a.mem]
	if addr >= m.Words() {
		return errorAt(loc, "%s memory is full: word address %d is past %d", m.Name(), addr, m.Words()-1)
	}
	if a.img.Used[m][addr] {
		return errorAt(loc, "%s word address %d is already written (.org overlap)", m.Name(), addr)
	}
	a.img.Words[m][addr] = w
	a.img.Used[m][addr] = true
	a.addr[m]++
	return nil
}

func (a *assembler) directive(s stmt) error {
	one := func() (int64, error) {
		if len(s.items) != 1 || s.items[0].kind != itemExpr {
			return 0, errorAt(s.loc, "%s expects one value", s.name)
		}
		return a.eval(s.items[0].expr)
	}
	data := func() error {
		if a.mem == MemP {
			return errorAt(s.loc, "%s in .p: data goes in .x or .y", s.name)
		}
		return nil
	}
	switch s.name {
	case ".p":
		a.mem = MemP
	case ".x":
		a.mem = MemX
	case ".y":
		a.mem = MemY
	case ".org":
		v, err := one()
		if err != nil {
			return err
		}
		if v < 0 || v >= int64(a.mem.Words()) {
			return errorAt(s.loc, ".org %d is outside .%s (0 to %d)", v, a.mem.Name(), a.mem.Words()-1)
		}
		a.addr[a.mem] = int(v)
	case ".space":
		if err := data(); err != nil {
			return err
		}
		v, err := one()
		if err != nil {
			return err
		}
		if v < 0 || int64(a.addr[a.mem])+v > int64(a.mem.Words()) {
			return errorAt(s.loc, ".space %d does not fit .%s", v, a.mem.Name())
		}
		for i := int64(0); i < v; i++ {
			if a.emit {
				if err := a.put(s.loc, 0); err != nil {
					return err
				}
			} else {
				a.addr[a.mem]++
			}
		}
	case ".word", ".float":
		if err := data(); err != nil {
			return err
		}
		if len(s.items) == 0 {
			return errorAt(s.loc, "%s expects at least one value", s.name)
		}
		for _, it := range s.items {
			if !a.emit {
				a.addr[a.mem]++
				continue
			}
			var w uint32
			switch {
			case s.name == ".float" && it.kind == itemFloat:
				w = it.bits
			case s.name == ".float":
				return errorAt(it.loc, ".float expects float literals (1.0, not 1)")
			case it.kind == itemExpr:
				v, err := a.eval(it.expr)
				if err != nil {
					return err
				}
				if w, err = fit32(it.loc, v); err != nil {
					return err
				}
			default:
				return errorAt(it.loc, ".word expects integer values (.float for floats)")
			}
			if err := a.put(it.loc, uint64(w)); err != nil {
				return err
			}
		}
	case ".global", ".globl":
		if a.emit {
			a.globals = append(a.globals, s)
		}
	case ".equ", ".set":
		if len(s.items) != 2 || s.items[0].kind != itemExpr || s.items[1].kind != itemExpr {
			return errorAt(s.loc, "%s expects a name and a value", s.name)
		}
		id, ok := s.items[0].expr.(*ast.Identifier)
		if !ok {
			return errorAt(s.loc, "%s expects a name as first operand", s.name)
		}
		if reservedName(id.Name) {
			return errorAt(s.loc, "'%s' is a register name: it cannot be a symbol", id.Name)
		}
		v, err := a.eval(s.items[1].expr)
		if err != nil {
			if !a.emit && !a.symbols.IsDefined(id.Name) {
				a.symbols.DefineConstant(id.Name, 0, s.loc.Line)
			}
			return err
		}
		return a.define(s, id.Name, v, false)
	default:
		return errorAt(s.loc, "unknown directive %s", s.name)
	}
	return nil
}

// fit32 checks that v fits 32 bits, signed or unsigned
func fit32(loc ast.SourceLocation, v int64) (uint32, error) {
	if v < -(1<<31) || v > 0xFFFF_FFFF {
		return 0, errorAt(loc, "value %d does not fit 32 bits", v)
	}
	return uint32(v), nil
}

// flowChecks checks the rules of isa.md "Flow rules" that the layout decides
func (a *assembler) flowChecks() error {
	for _, r := range a.reps {
		if next, ok := a.pwords[r+1]; ok && isa.IsFlowAfterRep(next.op) {
			return errorAt(next.loc, "%s cannot follow rep (only nop and non-flow instructions repeat)",
				isa.Table[next.op].Name)
		}
	}
	for _, d := range a.do {
		if last, ok := a.pwords[d.end-1]; ok && isa.IsFlowEndOfLoop(last.op) {
			name := isa.Table[last.op].Name
			if last.op == isa.OpJCC {
				name = "a conditional jump"
			}
			return errorAt(last.loc, "%s cannot be the last instruction of a do body (do at %s)", name, d.loc)
		}
	}
	return nil
}
