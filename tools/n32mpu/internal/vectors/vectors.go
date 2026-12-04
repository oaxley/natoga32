// Package vectors reads the shared MPU encoding vectors
// (tests/data/mpu_encoding_vectors.txt) for the Go tests.
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package vectors

import (
	"bufio"
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
)

// Vector is one line of the file
type Vector struct {
	Line    int
	Word    uint64
	Illegal bool
	Text    string // the instruction text, or the note of an illegal word
}

// Path returns the path of the vector file, from this source file
func Path() string {
	_, file, _, _ := runtime.Caller(0)
	return filepath.Join(filepath.Dir(file), "..", "..", "..", "..", "tests", "data", "mpu_encoding_vectors.txt")
}

// Load reads the vector file
func Load() ([]Vector, error) {
	f, err := os.Open(Path())
	if err != nil {
		return nil, err
	}
	defer f.Close()
	var out []Vector
	sc := bufio.NewScanner(f)
	for n := 1; sc.Scan(); n++ {
		line := strings.TrimSpace(sc.Text())
		if line == "" || line[0] == '#' {
			continue
		}
		word, rest, _ := strings.Cut(line, " ")
		w, err := strconv.ParseUint(strings.TrimPrefix(word, "0x"), 16, 64)
		if err != nil {
			return nil, fmt.Errorf("line %d: %v", n, err)
		}
		v := Vector{Line: n, Word: w, Text: strings.TrimSpace(rest)}
		if strings.HasPrefix(v.Text, "!") {
			v.Illegal = true
			v.Text = strings.TrimSpace(v.Text[1:])
		}
		out = append(out, v)
	}
	return out, sc.Err()
}
