package expr

import (
	"strings"
	"testing"

	"github.com/natoga32/n32asmlib/ast"
	"github.com/natoga32/n32asmlib/symbol"
)

func num(v int64) ast.Expression { return &ast.Number{Value: v} }

func TestEvalOperators(t *testing.T) {
	syms := symbol.New()
	if err := syms.DefineConstant("K", 10, 1); err != nil {
		t.Fatal(err)
	}
	ev := &Evaluator{Symbols: syms, PC: 0x100}
	cases := []struct {
		e    ast.Expression
		want int64
	}{
		{&ast.BinaryOp{Op: "+", Left: &ast.Identifier{Name: "K"}, Right: num(2)}, 12},
		{&ast.BinaryOp{Op: ">>", Left: num(-8), Right: num(1)}, -4},
		{&ast.UnaryOp{Op: "~", Operand: num(0)}, -1},
		{&ast.CurrentPC{}, 0x100},
		{&ast.CharLiteral{Char: 'A'}, 65},
	}
	for i, c := range cases {
		got, err := ev.Eval(c.e)
		if err != nil || got != c.want {
			t.Errorf("case %d: got %d, %v; want %d", i, got, err, c.want)
		}
	}
}

func TestEvalErrors(t *testing.T) {
	ev := &Evaluator{Symbols: symbol.New()}
	for _, e := range []ast.Expression{
		&ast.Identifier{Name: "nope"},
		&ast.BinaryOp{Op: "/", Left: num(1), Right: num(0)},
		&ast.StringLiteral{Text: "s"},
	} {
		if _, err := ev.Eval(e); err == nil {
			t.Errorf("%T: expected an error", e)
		}
	}
}

// custom is a node an assembler adds to the generic AST
type custom struct{ ast.Number }

func TestEvalExtension(t *testing.T) {
	ext := func(e ast.Expression, ev *Evaluator) (int64, bool, error) {
		if c, ok := e.(*custom); ok {
			return c.Value * 2, true, nil
		}
		return 0, false, nil
	}
	ev := &Evaluator{Symbols: symbol.New(), Ext: ext}
	got, err := ev.Eval(&ast.BinaryOp{Op: "+", Left: &custom{ast.Number{Value: 4}}, Right: num(1)})
	if err != nil || got != 9 {
		t.Fatalf("got %d, %v; want 9", got, err)
	}
	// without the extension the node is an error that names it
	ev.Ext = nil
	_, err = ev.Eval(&custom{})
	if err == nil || !strings.Contains(err.Error(), "custom") {
		t.Fatalf("got %v; want an error naming the node", err)
	}
}
