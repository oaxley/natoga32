// AST statement types for the NATOGA32 RISC-V assembler (Label and Directive
// are the generic ones of n32asmlib/ast, re-exported in expression.go)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package ast

// Instruction represents an assembly instruction (e.g., "addi x1, x0, 10")
type Instruction struct {
	Opcode   string
	Operands []Expression
	Address  int // Set during semantic analysis
	Location SourceLocation
	Pseudo   string // the pseudo-instruction it was expanded from ("li"), or ""
}

func (i *Instruction) AstNode()      {}
func (i *Instruction) AstStatement() {}
