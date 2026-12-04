// Expression evaluator shared by the NATOGA32 assemblers
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package expr

import (
	"fmt"

	"github.com/natoga32/n32asmlib/ast"
	"github.com/natoga32/n32asmlib/symbol"
)

// Extension evaluates the nodes an assembler adds to the generic AST (the
// RISC-V relocations of n32asm). It returns handled = false for a node it
// does not know; the generic evaluator then reports it as an error.
type Extension func(e ast.Expression, ev *Evaluator) (value int64, handled bool, err error)

// Evaluator evaluates expressions in 64 bits against a symbol table
type Evaluator struct {
	Symbols *symbol.Table
	PC      int64     // value of $
	Ext     Extension // may be nil
	// Kind names a node that is not a value, for error messages; may be nil
	Kind func(e ast.Expression) string
}

// Eval evaluates e. Every operator of the parser is handled; anything else
// is an error, never 0.
func (ev *Evaluator) Eval(e ast.Expression) (int64, error) {
	if ev.Ext != nil {
		if v, ok, err := ev.Ext(e, ev); ok || err != nil {
			return v, err
		}
	}

	switch e := e.(type) {
	case *ast.Number:
		return e.Value, nil

	case *ast.CharLiteral:
		return int64(e.Char), nil

	case *ast.Identifier:
		// a name only listed in .global has no value yet: it is undefined
		if v, ok := ev.Symbols.Resolve(e.Name); ok {
			return v, nil
		}
		return 0, fmt.Errorf("%s: error: undefined symbol '%s'", e.Location, e.Name)

	case *ast.CurrentPC:
		return ev.PC, nil

	case *ast.UnaryOp:
		operand, err := ev.Eval(e.Operand)
		if err != nil {
			return 0, err
		}
		switch e.Op {
		case "-":
			return -operand, nil
		case "+":
			return operand, nil
		case "~":
			return ^operand, nil
		}
		return 0, fmt.Errorf("%s: error: unknown unary operator '%s'", e.Location, e.Op)

	case *ast.BinaryOp:
		left, err := ev.Eval(e.Left)
		if err != nil {
			return 0, err
		}
		right, err := ev.Eval(e.Right)
		if err != nil {
			return 0, err
		}
		return BinaryOp(e, left, right)
	}

	return 0, fmt.Errorf("%s: error: %s cannot be used in an expression", e.Pos(), ev.kind(e))
}

func (ev *Evaluator) kind(e ast.Expression) string {
	if ev.Kind != nil {
		return ev.Kind(e)
	}
	return Kind(e)
}

// Kind names a generic node that is not a value, for error messages
func Kind(e ast.Expression) string {
	if s, ok := e.(*ast.StringLiteral); ok {
		return fmt.Sprintf("string %q", s.Text)
	}
	return fmt.Sprintf("%T", e)
}

// BinaryOp applies a binary operator to two 64-bit values
func BinaryOp(e *ast.BinaryOp, left, right int64) (int64, error) {
	switch e.Op {
	case "+":
		return left + right, nil
	case "-":
		return left - right, nil
	case "*":
		return left * right, nil
	case "/":
		if right == 0 {
			return 0, fmt.Errorf("%s: error: division by zero", e.Location)
		}
		return left / right, nil
	case "%":
		if right == 0 {
			return 0, fmt.Errorf("%s: error: modulo by zero", e.Location)
		}
		return left % right, nil
	case "&":
		return left & right, nil
	case "|":
		return left | right, nil
	case "^":
		return left ^ right, nil
	case "<<", ">>":
		if right < 0 || right > 63 {
			return 0, fmt.Errorf("%s: error: shift amount %d out of range (0..63)", e.Location, right)
		}
		if e.Op == "<<" {
			return left << uint(right), nil
		}
		return left >> uint(right), nil // arithmetic shift: -8 >> 1 is -4
	}
	return 0, fmt.Errorf("%s: error: unknown operator '%s'", e.Location, e.Op)
}
