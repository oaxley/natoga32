// Command line of n32card, the NATOGA32 memory card tool
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.

// Package cli implements the n32card commands (spec 13 3.17)
package cli

import (
	"crypto/rand"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"github.com/natoga32/n32card/internal/card"
)

const usage = `usage:
  n32card format <file> --size 16|32|64|128 [--serial XXXXX] [--label TEXT] [--date N]
  n32card ls <file>
  n32card check <file> [--fix]
  n32card import <file> <game-id> <name> <type> <in>
  n32card export <file> <game-id> <name> <out>
  n32card rm <file> <game-id> <name>

game-id: 0x + 16 hex digits. type: save, replay, settings, user, 1-4 or 0x80-0xFF.
--date: seconds since 2026-01-01 00:00 UTC (default: now).`

// epoch is the origin of card dates
var epoch = time.Date(2026, 1, 1, 0, 0, 0, 0, time.UTC)

var errUsage = errors.New("usage")

var typeNames = map[uint8]string{
	card.TypeSave:     "save",
	card.TypeReplay:   "replay",
	card.TypeSettings: "settings",
	card.TypeUser:     "user",
}

// Run executes one command; returns the exit code (0 ok, 1 error or problems found, 2 usage)
func Run(args []string, stdout, stderr io.Writer) int {
	err := dispatch(args, stdout)
	switch {
	case err == nil:
		return 0
	case errors.Is(err, errUsage):
		if msg := strings.TrimPrefix(err.Error(), errUsage.Error()); msg != "" {
			fmt.Fprintf(stderr, "n32card%s\n", msg)
		}
		fmt.Fprintln(stderr, usage)
		return 2
	case errors.Is(err, errProblems):
		return 1
	default:
		fmt.Fprintf(stderr, "n32card: %v\n", err)
		return 1
	}
}

var errProblems = errors.New("problems found")

// parse splits the arguments into positional ones and the allowed flags.
// valued lists the flags that take a value, boolean the others.
func parse(args []string, valued, boolean []string) ([]string, map[string]string, error) {
	var pos []string
	flags := make(map[string]string)
	for i := 0; i < len(args); i++ {
		a := args[i]
		if !strings.HasPrefix(a, "-") || a == "-" {
			pos = append(pos, a)
			continue
		}
		name := strings.TrimLeft(a, "-")
		value, hasValue := "", false
		if k, v, ok := strings.Cut(name, "="); ok {
			name, value, hasValue = k, v, true
		}
		switch {
		case contains(valued, name):
			if !hasValue {
				if i+1 >= len(args) {
					return nil, nil, fmt.Errorf("%w: flag --%s needs a value", errUsage, name)
				}
				i++
				value = args[i]
			}
			flags[name] = value
		case contains(boolean, name) && !hasValue:
			flags[name] = "1"
		default:
			return nil, nil, fmt.Errorf("%w: unknown flag %s", errUsage, a)
		}
	}
	return pos, flags, nil
}

func contains(list []string, s string) bool {
	for _, x := range list {
		if x == s {
			return true
		}
	}
	return false
}

func dispatch(args []string, stdout io.Writer) error {
	if len(args) == 0 {
		return errUsage
	}
	cmd, rest := args[0], args[1:]
	type command struct {
		npos    int
		valued  []string
		boolean []string
		run     func(pos []string, flags map[string]string, stdout io.Writer) error
	}
	commands := map[string]command{
		"format": {1, []string{"size", "serial", "label", "date"}, nil, cmdFormat},
		"ls":     {1, nil, nil, cmdList},
		"check":  {1, nil, []string{"fix"}, cmdCheck},
		"import": {5, nil, nil, cmdImport},
		"export": {4, nil, nil, cmdExport},
		"rm":     {3, nil, nil, cmdRemove},
	}
	c, ok := commands[cmd]
	if !ok {
		return fmt.Errorf("%w: unknown command %q", errUsage, cmd)
	}
	pos, flags, err := parse(rest, c.valued, c.boolean)
	if err != nil {
		return err
	}
	if len(pos) != c.npos {
		return fmt.Errorf("%w: %s needs %d arguments", errUsage, cmd, c.npos)
	}
	return c.run(pos, flags, stdout)
}

func cmdFormat(pos []string, flags map[string]string, stdout io.Writer) error {
	sizeText, ok := flags["size"]
	if !ok {
		return fmt.Errorf("%w: format needs --size", errUsage)
	}
	size, err := strconv.Atoi(sizeText)
	if err != nil {
		return fmt.Errorf("--size %q: need 16, 32, 64 or 128", sizeText)
	}
	var serial uint32
	if s, ok := flags["serial"]; ok {
		if serial, err = card.PackSerial(s); err != nil {
			return err
		}
	} else if serial, err = randomSerial(); err != nil {
		return err
	}
	var date uint32
	if d, ok := flags["date"]; ok {
		v, err := strconv.ParseUint(d, 0, 32)
		if err != nil {
			return fmt.Errorf("--date %q: need seconds since 2026-01-01 UTC", d)
		}
		date = uint32(v)
	} else if s := time.Since(epoch) / time.Second; s > 0 && s <= 0xFFFFFFFF {
		date = uint32(s)
	}
	c, err := card.Format(size, serial, flags["label"], date)
	if err != nil {
		return err
	}
	return writeFile(pos[0], c.Image)
}

// randomSerial draws 5 base62 characters
func randomSerial() (uint32, error) {
	var v uint32
	var b [1]byte
	for n := 0; n < 5; {
		if _, err := rand.Read(b[:]); err != nil {
			return 0, err
		}
		if d := b[0] & 63; d <= 61 {
			v = v<<6 | uint32(d)
			n++
		}
	}
	return v, nil
}

// openCard reads and checks a card file
func openCard(path string) (*card.Card, error) {
	img, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	c, err := card.Open(img)
	if err != nil {
		return nil, fmt.Errorf("%s: %w", path, err)
	}
	return c, nil
}

// writeFile replaces a file through a temporary file in the same directory
func writeFile(path string, data []byte) error {
	f, err := os.CreateTemp(filepath.Dir(path), "."+filepath.Base(path)+".*.tmp")
	if err != nil {
		return err
	}
	tmp := f.Name()
	_, err = f.Write(data)
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err == nil {
		err = os.Chmod(tmp, 0o644)
	}
	if err == nil {
		err = os.Rename(tmp, path)
	}
	if err != nil {
		os.Remove(tmp)
	}
	return err
}

func parseGameID(s string) (uint64, error) {
	if len(s) != 18 || !strings.HasPrefix(s, "0x") && !strings.HasPrefix(s, "0X") {
		return 0, fmt.Errorf("game ID %q: need 0x and 16 hex digits", s)
	}
	v, err := strconv.ParseUint(s[2:], 16, 64)
	if err != nil {
		return 0, fmt.Errorf("game ID %q: need 0x and 16 hex digits", s)
	}
	return v, nil
}

func parseType(s string) (uint8, error) {
	for t, name := range typeNames {
		if s == name {
			return t, nil
		}
	}
	v, err := strconv.ParseUint(s, 0, 8)
	if err != nil || !card.ValidType(uint8(v)) {
		return 0, fmt.Errorf("type %q: need save, replay, settings, user, 1-4 or 0x80-0xFF", s)
	}
	return uint8(v), nil
}

func typeName(t uint8) string {
	if name, ok := typeNames[t]; ok {
		return name
	}
	return fmt.Sprintf("%#02x", t)
}

func cmdList(pos []string, _ map[string]string, stdout io.Writer) error {
	c, err := openCard(pos[0])
	if err != nil {
		return err
	}
	l := c.Layout()
	dirty := ""
	if c.Dirty() {
		dirty = " (dirty)"
	}
	fmt.Fprintf(stdout, "card %d MiB, serial %s, label %q, date %d%s\n",
		l.MiB, card.UnpackSerial(c.Serial()), c.Label(), c.Date(), dirty)
	fmt.Fprintf(stdout, "%d of %d data blocks free, next sequence %d\n",
		c.FreeHint(), l.Blocks-l.DataStart, c.NextSeq())
	for _, e := range c.List() {
		fmt.Fprintf(stdout, "0x%016x %-8s %10d seq %-6d crc %08x %s\n",
			e.GameID, typeName(e.Type), e.Size, e.Seq, e.CRC, e.Name)
	}
	return nil
}

func cmdCheck(pos []string, flags map[string]string, stdout io.Writer) error {
	c, err := openCard(pos[0])
	if err != nil {
		return err
	}
	_, fix := flags["fix"]
	before := append([]byte(nil), c.Image...)
	problems, err := c.Check(fix, nil)
	if err != nil {
		return err
	}
	for _, p := range problems {
		fmt.Fprintln(stdout, p)
	}
	if fix {
		if string(before) != string(c.Image) {
			if err := writeFile(pos[0], c.Image); err != nil {
				return err
			}
		}
		// what is left after the fix (CRC mismatches)
		left, err := c.Check(false, nil)
		if err != nil {
			return err
		}
		if len(left) > 0 {
			return errProblems
		}
		return nil
	}
	if len(problems) > 0 {
		return errProblems
	}
	return nil
}

func cmdImport(pos []string, _ map[string]string, _ io.Writer) error {
	game, err := parseGameID(pos[1])
	if err != nil {
		return err
	}
	typ, err := parseType(pos[3])
	if err != nil {
		return err
	}
	data, err := os.ReadFile(pos[4])
	if err != nil {
		return err
	}
	c, err := openCard(pos[0])
	if err != nil {
		return err
	}
	if err := c.Import(game, pos[2], typ, data, nil); err != nil {
		return err
	}
	return writeFile(pos[0], c.Image)
}

func cmdExport(pos []string, _ map[string]string, _ io.Writer) error {
	game, err := parseGameID(pos[1])
	if err != nil {
		return err
	}
	c, err := openCard(pos[0])
	if err != nil {
		return err
	}
	data, err := c.Export(game, pos[2])
	if err != nil {
		return err
	}
	return writeFile(pos[3], data)
}

func cmdRemove(pos []string, _ map[string]string, _ io.Writer) error {
	game, err := parseGameID(pos[1])
	if err != nil {
		return err
	}
	c, err := openCard(pos[0])
	if err != nil {
		return err
	}
	if err := c.Remove(game, pos[2], nil); err != nil {
		return err
	}
	return writeFile(pos[0], c.Image)
}
