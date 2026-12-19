// \@: a number unique to each macro expansion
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

func TestUniqueLabelsTwoCalls(t *testing.T) {
	got, err := lines(t, ".macro M\nx\\@:\nj x\\@\n.endm\nM\nM\n")
	if err != nil {
		t.Fatal(err)
	}
	want := "x0:|j x0|x1:|j x1"
	if strings.Join(got, "|") != want {
		t.Errorf("got %q, want %q", strings.Join(got, "|"), want)
	}
}

func TestUniqueLabelTokenTypes(t *testing.T) {
	l := lexer.New(".macro M\nx\\@:\nj x\\@\n\\@\n.endm\nM\n")
	p := New("")
	out, err := p.Process(l.Tokenize())
	if err != nil {
		t.Fatal(err)
	}
	var got []token.Token
	for _, tk := range out {
		if tk.Type != token.EOL && tk.Type != token.EOF {
			got = append(got, tk)
		}
	}
	want := []token.Token{
		{Type: token.LABEL, Value: "x0:"},
		{Type: token.IDENT, Value: "j"},
		{Type: token.IDENT, Value: "x0"},
		{Type: token.NUMBER, Value: "0"},
	}
	if len(got) != len(want) {
		t.Fatalf("got %v", got)
	}
	for i := range want {
		if got[i].Type != want[i].Type || got[i].Value != want[i].Value {
			t.Errorf("token %d: %v %q, want %v %q", i, got[i].Type, got[i].Value, want[i].Type, want[i].Value)
		}
	}
}

func TestUniqueLabelWithPaste(t *testing.T) {
	got, err := lines(t, ".macro L n\nlab##\\n##\\@:\n.endm\nL q\n")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(got, "|") != "labq0:" {
		t.Errorf("got %q", got)
	}
}

func TestUniqueNumberAlone(t *testing.T) {
	got, err := lines(t, ".macro N\n.word \\@\n.endm\nN\nN\nN\n")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(got, "|") != ".word 0|.word 1|.word 2" {
		t.Errorf("got %q", got)
	}
}

func TestUniqueNumberSeparated(t *testing.T) {
	// a space before \@: no joining
	got, err := lines(t, ".macro N\nx \\@:\n.endm\nN\n")
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(got, "|") != "x 0:" {
		t.Errorf("got %q", got)
	}
}

func TestUniqueNumberNested(t *testing.T) {
	got, err := lines(t, ".macro B\nb\\@:\n.endm\n.macro A\na\\@:\nB\n.endm\nA\nA\n")
	if err != nil {
		t.Fatal(err)
	}
	if len(got) != 4 {
		t.Fatalf("got %q", got)
	}
	seen := map[string]bool{}
	for _, g := range got {
		num := strings.TrimSuffix(g[1:], ":")
		if seen[num] {
			t.Errorf("number %s used twice in %q", num, got)
		}
		seen[num] = true
	}
	if !strings.HasPrefix(got[0], "a") || !strings.HasPrefix(got[1], "b") ||
		!strings.HasPrefix(got[2], "a") || !strings.HasPrefix(got[3], "b") {
		t.Errorf("got %q", got)
	}
}

func TestUniqueNumberOutsideMacro(t *testing.T) {
	for _, src := range []string{"nop\nx\\@:\n", "\\@\n"} {
		_, err := lines(t, src)
		if err == nil || !strings.Contains(err.Error(), "error: \\@ outside a macro") {
			t.Errorf("%q: err = %v", src, err)
		}
	}
	_, err := lines(t, "nop\nx\\@:\n")
	if err == nil || !strings.HasPrefix(err.Error(), "line 2: ") {
		t.Errorf("err = %v", err)
	}
}
