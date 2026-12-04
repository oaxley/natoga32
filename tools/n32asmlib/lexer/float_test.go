// Float literals: opt-in for n32mpu (11 3.13)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package lexer

import (
	"testing"

	"github.com/natoga32/n32asmlib/token"
)

func TestFloatsOffByDefault(t *testing.T) {
	toks := New("li f0, 1.5\n").Tokenize()
	for _, tk := range toks {
		if tk.Type == token.FLOAT {
			t.Fatalf("FLOAT token without SetFloats: %v", toks)
		}
	}
}

func TestFloatLiterals(t *testing.T) {
	cases := []struct {
		in    string
		types []token.Type
		vals  []string
	}{
		{"1.5", []token.Type{token.FLOAT}, []string{"1.5"}},
		{"0.25", []token.Type{token.FLOAT}, []string{"0.25"}},
		{"3e-4", []token.Type{token.FLOAT}, []string{"3e-4"}},
		{"1E+5", []token.Type{token.FLOAT}, []string{"1E+5"}},
		{"2.5e3", []token.Type{token.FLOAT}, []string{"2.5e3"}},
		{"-0.5", []token.Type{token.MINUS, token.FLOAT}, []string{"-", "0.5"}},
		{"12", []token.Type{token.NUMBER}, []string{"12"}},
		{"0x1e5", []token.Type{token.NUMBER}, []string{"0x1e5"}},  // hex: no exponent
		{"1_000", []token.Type{token.NUMBER}, []string{"1_000"}},
		{"3e", []token.Type{token.NUMBER, token.IDENT}, []string{"3", "e"}},       // no exponent digits
		{"1.x", []token.Type{token.NUMBER, token.DIRECTIVE}, []string{"1", ".x"}}, // no fraction digit
	}
	for _, c := range cases {
		l := New(c.in + "\n")
		l.SetFloats(true)
		toks := l.Tokenize()
		var got []token.Token
		for _, tk := range toks {
			if tk.Type != token.EOL && tk.Type != token.EOF {
				got = append(got, tk)
			}
		}
		if len(got) != len(c.types) {
			t.Errorf("%q: got %v", c.in, got)
			continue
		}
		for i := range got {
			if got[i].Type != c.types[i] || got[i].Value != c.vals[i] {
				t.Errorf("%q: token %d = %v, want %v %q", c.in, i, got[i], c.types[i], c.vals[i])
			}
		}
	}
}
