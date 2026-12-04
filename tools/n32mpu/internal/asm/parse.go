// Package asm is the n32mpu assembler: it parses the MPU syntax
// (docs/console/mpu/isa.md "Assembly syntax") from the tokens of n32asmlib,
// lays out the P, X and Y memories, encodes the instructions and checks them.
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package asm

import (
	"fmt"
	"math"
	"strconv"
	"strings"

	"github.com/natoga32/n32asmlib/ast"
	"github.com/natoga32/n32asmlib/helpers"
	"github.com/natoga32/n32asmlib/token"
	"github.com/natoga32/n32mpu/internal/isa"
)

// itemKind is the kind of one operand
type itemKind int

const (
	itemReg   itemKind = iota // a register name
	itemExpr                  // an integer expression
	itemFloat                 // a float literal, with its sign
	itemMem                   // x:... or y:...
)

// item is one operand of an instruction or a directive
type item struct {
	kind itemKind
	loc  ast.SourceLocation
	reg  int            // itemReg
	expr ast.Expression // itemExpr; itemMem when absolute
	bits uint32         // itemFloat: binary32 bits
	// itemMem
	mem      byte // 'x' or 'y'
	indirect bool // (rk) forms
	rk       int  // 0-7
	mode     int
}

// stmtKind is the kind of a statement
type stmtKind int

const (
	stmtLabel stmtKind = iota
	stmtDirective
	stmtInstr
)

// stmt is one label, directive or instruction
type stmt struct {
	kind  stmtKind
	loc   ast.SourceLocation
	name  string // label name, directive (".word") or mnemonic, lower case except labels
	items []item
}

// reservedName tells whether name cannot be a symbol: a register, x or y
func reservedName(name string) bool {
	if _, ok := isa.ParseReg(name); ok {
		return true
	}
	n := strings.ToLower(name)
	return n == "x" || n == "y"
}

type parser struct {
	toks []token.Token
	pos  int
}

func location(tok token.Token) ast.SourceLocation {
	return ast.SourceLocation{Filename: tok.Filename, Line: tok.Row, Column: tok.Col}
}

func errorAt(loc ast.SourceLocation, format string, args ...any) error {
	return fmt.Errorf("%s: error: %s", loc, fmt.Sprintf(format, args...))
}

func (p *parser) peek() token.Token {
	if p.pos >= len(p.toks) {
		return token.Token{Type: token.EOF}
	}
	return p.toks[p.pos]
}

func (p *parser) peekAt(n int) token.Token {
	if p.pos+n >= len(p.toks) {
		return token.Token{Type: token.EOF}
	}
	return p.toks[p.pos+n]
}

func (p *parser) advance() token.Token {
	t := p.peek()
	if p.pos < len(p.toks) {
		p.pos++
	}
	return t
}

func endOfLine(t token.Token) bool { return t.Type == token.EOL || t.Type == token.EOF }

// memPrefix tells whether t is "x:" or "y:" and returns the memory
func memPrefix(t token.Token) (byte, bool) {
	if t.Type != token.LABEL {
		return 0, false
	}
	switch strings.ToLower(t.Value) {
	case "x:":
		return 'x', true
	case "y:":
		return 'y', true
	}
	return 0, false
}

func describe(t token.Token) string {
	switch t.Type {
	case token.EOL:
		return "the end of the line"
	case token.EOF:
		return "the end of the file"
	}
	return fmt.Sprintf("'%s'", t.Value)
}

// parse turns the preprocessed tokens into statements
func parse(toks []token.Token) ([]stmt, error) {
	p := &parser{toks: toks}
	var out []stmt
	for p.peek().Type != token.EOF {
		t := p.peek()
		switch t.Type {
		case token.EOL:
			p.advance()
			continue
		case token.LABEL:
			if _, ok := memPrefix(t); ok {
				return nil, errorAt(location(t), "x and y cannot be label names")
			}
			p.advance()
			name := strings.TrimSuffix(t.Value, ":")
			if reservedName(name) {
				return nil, errorAt(location(t), "'%s' is a register name: it cannot be a label", name)
			}
			out = append(out, stmt{kind: stmtLabel, loc: location(t), name: name})
			continue
		case token.DIRECTIVE, token.IDENT:
			p.advance()
			kind := stmtInstr
			if t.Type == token.DIRECTIVE {
				kind = stmtDirective
			}
			// .global and .equ take names: a register name there is an error, not a register
			dir := strings.ToLower(t.Value)
			items, err := p.items(dir == ".global" || dir == ".globl" || dir == ".equ" || dir == ".set")
			if err != nil {
				return nil, err
			}
			out = append(out, stmt{kind: kind, loc: location(t), name: strings.ToLower(t.Value), items: items})
		default:
			return nil, errorAt(location(t), "expected a label, a directive or an instruction, found %s", describe(t))
		}
		if t := p.peek(); !endOfLine(t) {
			return nil, errorAt(location(t), "unexpected %s", describe(t))
		}
	}
	return out, nil
}

// items reads the operands up to the end of the line. Commas separate
// operands; the moves after the operands are separated by spaces, so a
// comma between two items is optional. names: plain identifiers (.global).
func (p *parser) items(names bool) ([]item, error) {
	var out []item
	for !endOfLine(p.peek()) {
		if len(out) > 0 && p.peek().Type == token.COMMA {
			p.advance()
		}
		it, err := p.item(names)
		if err != nil {
			return nil, err
		}
		out = append(out, it)
	}
	return out, nil
}

func (p *parser) item(names bool) (item, error) {
	t := p.peek()
	loc := location(t)

	// x: and y: memory operands
	if mem, ok := memPrefix(t); ok {
		p.advance()
		return p.memItem(mem, loc)
	}

	// a name (.global, .equ): a register name is refused later, as a symbol name
	if t.Type == token.IDENT && names && reservedName(t.Value) {
		p.advance()
		return item{kind: itemExpr, loc: loc, expr: &ast.Identifier{Name: t.Value, Location: loc}}, nil
	}

	// a register name alone
	if t.Type == token.IDENT && !names {
		if n, ok := isa.ParseReg(t.Value); ok {
			p.advance()
			if op := p.peek(); operator(op.Type) != "" {
				return item{}, errorAt(loc, "'%s' cannot be used in an expression", t.Value)
			}
			return item{kind: itemReg, loc: loc, reg: n}, nil
		}
	}

	// a float literal, with its sign
	sign := 0
	if (t.Type == token.MINUS || t.Type == token.PLUS) && p.peekAt(1).Type == token.FLOAT {
		sign = 1
	}
	if p.peekAt(sign).Type == token.FLOAT {
		neg := t.Type == token.MINUS
		ft := p.peekAt(sign)
		p.pos += sign + 1
		if op := p.peek(); operator(op.Type) != "" {
			return item{}, errorAt(location(op), "a float literal cannot be part of an expression")
		}
		f, err := strconv.ParseFloat(ft.Value, 32)
		if err != nil || math.IsInf(f, 0) {
			return item{}, errorAt(location(ft), "float literal %s does not fit binary32", ft.Value)
		}
		bits := math.Float32bits(float32(f))
		if neg {
			bits ^= 0x8000_0000
		}
		return item{kind: itemFloat, loc: loc, bits: bits}, nil
	}

	e, err := p.expression(0)
	if err != nil {
		return item{}, err
	}
	return item{kind: itemExpr, loc: loc, expr: e}, nil
}

// memItem reads what follows x: or y:, an address register form or an
// absolute address
func (p *parser) memItem(mem byte, loc ast.SourceLocation) (item, error) {
	it := item{kind: itemMem, loc: loc, mem: mem}
	if p.peek().Type == token.LPAREN && p.peekAt(1).Type == token.IDENT && p.peekAt(2).Type == token.RPAREN {
		if n, ok := isa.ParseReg(p.peekAt(1).Value); ok {
			if n < isa.RegR0 || n >= isa.RegN0 {
				return it, errorAt(location(p.peekAt(1)), "the address register must be r0-r7, not %s", isa.RegName(n))
			}
			p.pos += 3
			it.indirect, it.rk, it.mode = true, n-isa.RegR0, isa.ModePlain
			sign := p.peek().Type
			if sign != token.PLUS && sign != token.MINUS {
				return it, nil
			}
			p.advance()
			it.mode = map[token.Type]int{token.PLUS: isa.ModeInc, token.MINUS: isa.ModeDec}[sign]
			if nt := p.peek(); nt.Type == token.IDENT {
				if nn, ok := isa.ParseReg(nt.Value); ok && nn >= isa.RegN0 && nn < isa.RegM0 {
					p.advance()
					if nn-isa.RegN0 != it.rk {
						return it, errorAt(location(nt), "(r%d) steps by n%d, not %s", it.rk, it.rk, nt.Value)
					}
					it.mode = map[token.Type]int{token.PLUS: isa.ModeAddN, token.MINUS: isa.ModeSubN}[sign]
				}
			}
			return it, nil
		}
	}
	e, err := p.expression(0)
	if err != nil {
		return it, err
	}
	it.expr = e
	return it, nil
}

// operator precedence, as in n32asm
var precedence = map[string]int{
	"|": 1, "^": 2, "&": 3, "<<": 4, ">>": 4, "+": 5, "-": 5, "*": 6, "/": 6, "%": 6,
}

func operator(t token.Type) string {
	return map[token.Type]string{
		token.PLUS: "+", token.MINUS: "-", token.STAR: "*", token.SLASH: "/", token.MODULO: "%",
		token.LSHIFT: "<<", token.RSHIFT: ">>", token.AND: "&", token.OR: "|", token.XOR: "^",
	}[t]
}

func (p *parser) expression(minPrec int) (ast.Expression, error) {
	left, err := p.primary()
	if err != nil {
		return nil, err
	}
	for {
		op := operator(p.peek().Type)
		prec, ok := precedence[op]
		if op == "" || !ok || prec < minPrec {
			return left, nil
		}
		opTok := p.advance()
		right, err := p.expression(prec + 1)
		if err != nil {
			return nil, err
		}
		left = &ast.BinaryOp{Op: op, Left: left, Right: right, Location: location(opTok)}
	}
}

func (p *parser) primary() (ast.Expression, error) {
	t := p.advance()
	loc := location(t)
	switch t.Type {
	case token.NUMBER:
		v, err := helpers.ParseNumber(t.Value)
		if err != nil {
			return nil, errorAt(loc, "invalid number %q: %v", t.Value, err)
		}
		return &ast.Number{Value: v, Location: loc}, nil
	case token.CHAR:
		v, err := helpers.CharValue(t.Value)
		if err != nil {
			return nil, errorAt(loc, "%v", err)
		}
		return &ast.CharLiteral{Char: rune(v), Location: loc}, nil
	case token.IDENT:
		if reservedName(t.Value) {
			return nil, errorAt(loc, "'%s' cannot be used in an expression", t.Value)
		}
		return &ast.Identifier{Name: t.Value, Location: loc}, nil
	case token.DOLLAR:
		return &ast.CurrentPC{Location: loc}, nil
	case token.FLOAT:
		return nil, errorAt(loc, "a float literal cannot be part of an expression")
	case token.MINUS, token.PLUS, token.TILDE:
		operand, err := p.primary()
		if err != nil {
			return nil, err
		}
		return &ast.UnaryOp{Op: t.Value, Operand: operand, Location: loc}, nil
	case token.LPAREN:
		e, err := p.expression(0)
		if err != nil {
			return nil, err
		}
		if c := p.advance(); c.Type != token.RPAREN {
			return nil, errorAt(location(c), "expected ')', found %s", describe(c))
		}
		return e, nil
	}
	return nil, errorAt(loc, "expected a value, found %s", describe(t))
}
