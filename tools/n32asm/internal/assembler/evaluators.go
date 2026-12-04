package assembler

import (
	"fmt"

	"github.com/natoga32/n32asm/internal/arch"
	"github.com/natoga32/n32asm/internal/ast"
	"github.com/natoga32/n32asmlib/expr"
	"github.com/natoga32/n32asmlib/symbol"
)

// getExprLocation returns the location of an expression
func getExprLocation(e ast.Expression) ast.SourceLocation {
	if e == nil {
		return ast.SourceLocation{}
	}
	return e.Pos()
}

// evalImmediateWithError evaluates an expression as a 32-bit immediate value.
// It is evalExpressionWithError truncated to 32 bits; %pcrel_lo is refused
// here because only evalIImmediate knows the paired auipc.
func evalImmediateWithError(expr ast.Expression, symbols *symbol.Table, pc int64) (int32, error) {
	if lo, ok := expr.(*ast.PCRelLo); ok {
		return 0, fmt.Errorf("%s: error: %%pcrel_lo must be the whole immediate of an I-type or S-type instruction", lo.Location)
	}
	val, err := evalExpressionWithError(expr, symbols, pc)
	return int32(val), err
}

// evalExpressionWithError evaluates an expression in 64 bits. pc is the value of $.
// Every operator of the parser is handled; anything else is an error, never 0.
func evalExpressionWithError(e ast.Expression, symbols *symbol.Table, pc int64) (int64, error) {
	ev := &expr.Evaluator{Symbols: symbols, PC: pc, Ext: evalRelocation, Kind: exprKind}
	return ev.Eval(e)
}

// evalRelocation evaluates the RISC-V relocation nodes (%hi, %lo, %pcrel_hi,
// %pcrel_lo) for the generic evaluator
func evalRelocation(e ast.Expression, ev *expr.Evaluator) (int64, bool, error) {
	switch e := e.(type) {
	case *ast.HiRel:
		val, err := ev.Eval(e.Expr)
		if err != nil {
			return 0, true, err
		}
		return (val + 0x800) >> 12, true, nil

	case *ast.LoRel:
		val, err := ev.Eval(e.Expr)
		if err != nil {
			return 0, true, err
		}
		return val & 0xFFF, true, nil

	case *ast.PCRelHi:
		val, err := ev.Eval(e.Expr)
		if err != nil {
			return 0, true, err
		}
		return (val - ev.PC + 0x800) >> 12, true, nil

	case *ast.PCRelLo:
		return 0, true, fmt.Errorf("%s: error: %%pcrel_lo must be the whole immediate of an I-type or S-type instruction", e.Location)
	}
	return 0, false, nil
}

// exprKind names an expression that is not a value, for error messages
func exprKind(e ast.Expression) string {
	if _, ok := e.(*ast.OffsetBase); ok {
		return "offset(register)"
	}
	return expr.Kind(e)
}

// evalRegister evaluates a register operand of instr: x0..x31 or an ABI name
// (case-insensitive). Anything else is an error, never a silent x0.
func evalRegister(instr *ast.Instruction, expr ast.Expression) (uint32, error) {
	ident, ok := expr.(*ast.Identifier)
	if !ok {
		return 0, fmt.Errorf("%s: error: %s: expected a register", instr.Location, instr.Opcode)
	}
	if reg, ok := arch.LookupRegister(ident.Name); ok {
		return reg, nil
	}
	// operands made by a pseudo-instruction expansion have no location
	loc := ident.Location
	if loc.Line == 0 {
		loc = instr.Location
	}
	return 0, fmt.Errorf("%s: error: '%s' is not a register", loc, ident.Name)
}
