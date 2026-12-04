// Float literals in included files (n32mpu)
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package preprocess

import (
	"os"
	"path/filepath"
	"testing"

	"github.com/natoga32/n32asmlib/token"
)

func includeFloat(t *testing.T, floats bool) []token.Token {
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, "f.inc"), []byte("li f0, 1.5\n"), 0644); err != nil {
		t.Fatal(err)
	}
	p := New(dir)
	p.SetFloats(floats)
	out, err := p.Process([]token.Token{
		{Type: token.DIRECTIVE, Value: ".include", Row: 1},
		{Type: token.STRING, Value: "\"f.inc\"", Row: 1},
		{Type: token.EOL, Row: 1},
		{Type: token.EOF, Row: 2},
	})
	if err != nil {
		t.Fatal(err)
	}
	return out
}

func hasFloat(toks []token.Token) bool {
	for _, tk := range toks {
		if tk.Type == token.FLOAT {
			return tk.Value == "1.5"
		}
	}
	return false
}

func TestIncludeFloats(t *testing.T) {
	if !hasFloat(includeFloat(t, true)) {
		t.Error("SetFloats(true): the included file has no FLOAT token")
	}
	if hasFloat(includeFloat(t, false)) {
		t.Error("default: the included file has a FLOAT token")
	}
}
