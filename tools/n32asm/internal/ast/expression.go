// AST expression types for the NATOGA32 RISC-V assembler. The generic nodes
// live in n32asmlib/ast and are re-exported here; this file adds the RISC-V
// ones (relocations, offset(base)).
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package ast

import libast "github.com/natoga32/n32asmlib/ast"

// Generic nodes, shared with the other assemblers
type (
	Node           = libast.Node
	Statement      = libast.Statement
	Expression     = libast.Expression
	Program        = libast.Program
	SourceLocation = libast.SourceLocation
	Number         = libast.Number
	Identifier     = libast.Identifier
	StringLiteral  = libast.StringLiteral
	CharLiteral    = libast.CharLiteral
	CurrentPC      = libast.CurrentPC
	BinaryOp       = libast.BinaryOp
	UnaryOp        = libast.UnaryOp
	Label          = libast.Label
	Directive      = libast.Directive
)

// Relocation types for address calculations

// RelocExpr is the base interface for relocation expressions
type RelocExpr interface {
	Expression
	reloc()
}

// HiRel represents %hi(expr) - absolute high 20 bits
type HiRel struct {
	Expr     Expression
	Location SourceLocation
}

func (h *HiRel) AstNode()            {}
func (h *HiRel) AstExpression()      {}
func (h *HiRel) Pos() SourceLocation { return h.Location }
func (h *HiRel) reloc()              {}

// LoRel represents %lo(expr) - absolute low 12 bits
type LoRel struct {
	Expr     Expression
	Location SourceLocation
}

func (l *LoRel) AstNode()            {}
func (l *LoRel) AstExpression()      {}
func (l *LoRel) Pos() SourceLocation { return l.Location }
func (l *LoRel) reloc()              {}

// PCRelHi represents %pcrel_hi(expr) - PC-relative high 20 bits
type PCRelHi struct {
	Expr     Expression
	Location SourceLocation
}

func (p *PCRelHi) AstNode()            {}
func (p *PCRelHi) AstExpression()      {}
func (p *PCRelHi) Pos() SourceLocation { return p.Location }
func (p *PCRelHi) reloc()              {}

// PCRelLo represents %pcrel_lo(expr) - PC-relative low 12 bits
type PCRelLo struct {
	Expr     Expression
	Location SourceLocation
}

func (p *PCRelLo) AstNode()            {}
func (p *PCRelLo) AstExpression()      {}
func (p *PCRelLo) Pos() SourceLocation { return p.Location }
func (p *PCRelLo) reloc()              {}

// OffsetBase represents an offset(base) expression for load/store instructions
// Example: 4(sp) where offset=4, base=sp
// This is the standard RISC-V syntax for memory access instructions
type OffsetBase struct {
	Offset   Expression // The offset expression (can be immediate, symbol, etc.)
	Base     Expression // The base register (must be register identifier)
	Location SourceLocation
}

func (o *OffsetBase) AstNode()            {}
func (o *OffsetBase) AstExpression()      {}
func (o *OffsetBase) Pos() SourceLocation { return o.Location }
