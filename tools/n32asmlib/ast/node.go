// AST node interfaces shared by the NATOGA32 assemblers
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package ast

// Node is the base interface for all AST nodes. The marker methods are
// exported so that each assembler can add its own node types.
type Node interface {
	AstNode()
}

// Statement represents a statement in the program
type Statement interface {
	Node
	AstStatement()
}

// Expression represents an expression (operand)
type Expression interface {
	Node
	AstExpression()
	// Pos returns the location of the expression in the source
	Pos() SourceLocation
}

// Program is the root AST node containing all statements
type Program struct {
	Statements []Statement
}

func (p *Program) AstNode() {}

// AddStatement adds a statement to the program
func (p *Program) AddStatement(stmt Statement) {
	p.Statements = append(p.Statements, stmt)
}
