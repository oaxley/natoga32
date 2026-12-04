// Macros with no parameter used inside an operand list
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package preprocess

import (
	"strings"
	"testing"

	"github.com/natoga32/n32asmlib/lexer"
	"github.com/natoga32/n32asmlib/token"
)

// lines runs the preprocessor on src and gives each output line as its token values joined by spaces
func lines(t *testing.T, src string) ([]string, error) {
	t.Helper()
	l := lexer.New(src)
	l.SetFloats(true)
	toks := l.Tokenize()
	p := New("")
	p.SetFloats(true)
	out, err := p.Process(toks)
	if err != nil {
		return nil, err
	}
	var res []string
	var cur []string
	for _, tk := range out {
		switch tk.Type {
		case token.EOL, token.EOF:
			if len(cur) > 0 {
				res = append(res, strings.Join(cur, " "))
			}
			cur = nil
		default:
			cur = append(cur, tk.Value)
		}
	}
	return res, nil
}

func TestMacroNoParamInsideLine(t *testing.T) {
	src := ".macro ONE\n1\n.endm\n.macro HALF\n0.5\n.endm\n" +
		".word ONE, 7\n.word 5, ONE, 9\n.float HALF, HALF, 2.0\nli f0, HALF\nONE\n"
	got, err := lines(t, src)
	if err != nil {
		t.Fatal(err)
	}
	want := []string{".word 1 , 7", ".word 5 , 1 , 9", ".float 0.5 , 0.5 , 2.0", "li f0 , 0.5", "1"}
	if strings.Join(got, "|") != strings.Join(want, "|") {
		t.Errorf("got  %q\nwant %q", got, want)
	}
}

func TestMacroParamsTakeTheLine(t *testing.T) {
	got, err := lines(t, ".macro two a, b\n.word \\a, \\b\n.endm\ntwo 3, 4\n")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(got, "|") != ".word 3 , 4" {
		t.Errorf("got %q", got)
	}
}

func TestMacroSeveralLinesInsideLine(t *testing.T) {
	_, err := lines(t, ".macro TWO\nnop\nnop\n.endm\n.word TWO, 1\n")
	if err == nil || !strings.Contains(err.Error(), "TWO") || !strings.Contains(err.Error(), "inside a line") {
		t.Errorf("err = %v", err)
	}
}
