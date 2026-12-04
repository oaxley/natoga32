// Generic AST expression and statement types shared by the NATOGA32 assemblers
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package ast

// Number represents a numeric literal
type Number struct {
	Value    int64
	Location SourceLocation
}

func (n *Number) AstNode()            {}
func (n *Number) AstExpression()      {}
func (n *Number) Pos() SourceLocation { return n.Location }

// Identifier represents a symbol reference
type Identifier struct {
	Name     string
	Location SourceLocation
}

func (i *Identifier) AstNode()            {}
func (i *Identifier) AstExpression()      {}
func (i *Identifier) Pos() SourceLocation { return i.Location }

// StringLiteral represents a string literal
type StringLiteral struct {
	Text     string
	Location SourceLocation
}

func (s *StringLiteral) AstNode()            {}
func (s *StringLiteral) AstExpression()      {}
func (s *StringLiteral) Pos() SourceLocation { return s.Location }

// CharLiteral represents a character literal
type CharLiteral struct {
	Char     rune
	Location SourceLocation
}

func (c *CharLiteral) AstNode()            {}
func (c *CharLiteral) AstExpression()      {}
func (c *CharLiteral) Pos() SourceLocation { return c.Location }

// CurrentPC represents the current program counter ($)
type CurrentPC struct {
	Location SourceLocation
}

func (c *CurrentPC) AstNode()            {}
func (c *CurrentPC) AstExpression()      {}
func (c *CurrentPC) Pos() SourceLocation { return c.Location }

// BinaryOp represents a binary operation (e.g., a + b)
type BinaryOp struct {
	Op       string // "+", "-", "*", "/", etc.
	Left     Expression
	Right    Expression
	Location SourceLocation
}

func (b *BinaryOp) AstNode()            {}
func (b *BinaryOp) AstExpression()      {}
func (b *BinaryOp) Pos() SourceLocation { return b.Location }

// UnaryOp represents a unary operation (e.g., -x)
type UnaryOp struct {
	Op       string // "+", "-" or "~"
	Operand  Expression
	Location SourceLocation
}

func (u *UnaryOp) AstNode()            {}
func (u *UnaryOp) AstExpression()      {}
func (u *UnaryOp) Pos() SourceLocation { return u.Location }

// Label represents a label definition (e.g., "main:")
type Label struct {
	Name     string
	Location SourceLocation
}

func (l *Label) AstNode()      {}
func (l *Label) AstStatement() {}

// Directive represents an assembler directive (e.g., ".text", ".byte 0x00")
type Directive struct {
	Name     string
	Args     []Expression
	Location SourceLocation
}

func (d *Directive) AstNode()      {}
func (d *Directive) AstStatement() {}
