// n32mpu is the assembler of the NATOGA32 MPU (docs/console/mpu/isa.md, 11 3.13).
//
//	n32mpu [-o out.mpuc] [-f mpuc] [-inc labels.inc] [-I dir]... source.s
//	n32mpu -d program.mpuc
//
// It writes the MPUC payload (the section list given to n32pack as the asset
// file) and, with -inc, an n32asm include file of the .global labels. With
// -d it lists an MPUC payload: P disassembled, X and Y in hex.
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package main

import (
	"flag"
	"fmt"
	"io"
	"os"
	"strings"

	"github.com/natoga32/n32mpu/internal/asm"
)

// includeDirs collects the repeatable -I option
type includeDirs []string

func (d *includeDirs) String() string     { return strings.Join(*d, ",") }
func (d *includeDirs) Set(v string) error { *d = append(*d, v); return nil }

func main() {
	os.Exit(run(os.Args[1:], os.Stdout, os.Stderr))
}

// run is the command; it returns the exit code
func run(args []string, stdout, stderr io.Writer) int {
	fs := flag.NewFlagSet("n32mpu", flag.ContinueOnError)
	fs.SetOutput(stderr)
	out := fs.String("o", "a.mpuc", "output file")
	format := fs.String("f", "mpuc", "output format: mpuc")
	inc := fs.String("inc", "", "also write the .global labels as an n32asm include file")
	disasm := fs.Bool("d", false, "list an MPUC payload instead of assembling")
	var dirs includeDirs
	fs.Var(&dirs, "I", "directory searched by .include after the source's directory (repeatable)")
	fs.Usage = func() {
		fmt.Fprintln(stderr, "usage: n32mpu [-o out.mpuc] [-f mpuc] [-inc labels.inc] [-I dir]... source.s")
		fmt.Fprintln(stderr, "       n32mpu -d program.mpuc")
		fs.PrintDefaults()
	}
	if err := fs.Parse(args); err != nil {
		return 2
	}
	if fs.NArg() != 1 {
		fs.Usage()
		return 2
	}
	input := fs.Arg(0)
	fail := func(err error) int {
		fmt.Fprintf(stderr, "n32mpu: %v\n", err)
		return 1
	}

	if *disasm {
		b, err := os.ReadFile(input)
		if err != nil {
			return fail(err)
		}
		img, err := asm.ReadMPUC(b)
		if err != nil {
			return fail(fmt.Errorf("%s: %v", input, err))
		}
		fmt.Fprint(stdout, asm.Listing(img))
		return 0
	}

	if *format != "mpuc" {
		return fail(fmt.Errorf("unknown output format %q (use mpuc)", *format))
	}
	src, err := os.ReadFile(input)
	if err != nil {
		return fail(err)
	}
	prog, err := asm.AssembleSource(string(src), input, dirs)
	if err != nil {
		return fail(err)
	}
	// both outputs are made before anything is written
	var incText string
	if *inc != "" {
		if incText, err = prog.Inc(input); err != nil {
			return fail(err)
		}
	}
	if err := os.WriteFile(*out, prog.MPUC(), 0644); err != nil {
		return fail(err)
	}
	if *inc != "" {
		if err := os.WriteFile(*inc, []byte(incText), 0644); err != nil {
			return fail(err)
		}
	}
	return 0
}
