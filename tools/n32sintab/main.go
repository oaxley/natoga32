// n32sintab writes the MPU sin table and its reference vectors (11 3.5.1):
//
//   - core/console/src/core/mpu/mpu_sin_table.h: T[k] = sin(k * pi / 2048), k = 0 to 1,024, as
//     binary32 bits correctly rounded, and the constant 1 / 2pi rounded to binary32;
//   - tests/libvc/mpu_sin_vectors.h: inputs with their fsin / fcos results and NV flag, computed
//     by the reference model below (the vector file is the spec, 11 4).
//
// Everything is computed with math/big, never with the host sin, so the output is the same on
// every machine. The model follows 3.5.1 step by step: each step is computed exactly, then rounded
// to binary32 with the MPU rules of 3.4 (nearest even, tininess after rounding, flush to zero).
//
// With -check it writes nothing and fails when a committed file differs from what it would write
// (the ctest mpu_sin_table_up_to_date).
package main

import (
	"bytes"
	"flag"
	"fmt"
	"math"
	"math/big"
	"os"
	"path/filepath"
	"strings"
)

const (
	entries      = 1025        // MPU_SIN_ENTRIES: a quarter wave and its end point
	intervals    = 1024        // per quarter wave
	prec         = 256         // bits: every exact step of the model fits
	canonicalNaN = 0x7FC0_0000 // 11 3.4
	tablePath    = "core/console/src/core/mpu/mpu_sin_table.h"
	vectorsPath  = "tests/libvc/mpu_sin_vectors.h"
)

func main() {
	root := flag.String("root", ".", "repository root")
	check := flag.Bool("check", false, "fail if a generated file differs, write nothing")
	flag.Parse()

	if err := run(*root, *check); err != nil {
		fmt.Fprintln(os.Stderr, "n32sintab:", err)
		os.Exit(1)
	}
}

func run(root string, check bool) error {
	tab := table()
	outputs := []struct{ path, text string }{
		{tablePath, renderTable(tab)},
		{vectorsPath, renderVectors(tab)},
	}
	stale := 0
	for _, o := range outputs {
		path := filepath.Join(root, o.path)
		if check {
			got, err := os.ReadFile(path)
			if err != nil || !bytes.Equal(got, []byte(o.text)) {
				fmt.Fprintf(os.Stderr, "n32sintab: %s is not up to date\n", o.path)
				stale++
			}
			continue
		}
		if err := os.WriteFile(path, []byte(o.text), 0o644); err != nil {
			return err
		}
	}
	if stale > 0 {
		return fmt.Errorf("%d file(s) to regenerate: run n32sintab -root <repository>", stale)
	}
	return nil
}

// --- high-precision constants ---

func newF() *big.Float { return new(big.Float).SetPrec(prec).SetMode(big.ToNearestEven) }

// arctanInv returns atan(1 / n) by its series
func arctanInv(n int64) *big.Float {
	x := newF().Quo(newF().SetInt64(1), newF().SetInt64(n))
	x2 := newF().Mul(x, x)
	sum := newF().Set(x)
	term := newF().Set(x)
	eps := newF().SetMantExp(newF().SetInt64(1), -prec-8)
	for k := int64(1); ; k++ {
		term.Mul(term, x2)
		t := newF().Quo(term, newF().SetInt64(2*k+1))
		if t.Cmp(eps) < 0 {
			break
		}
		if k%2 == 1 {
			sum.Sub(sum, t)
		} else {
			sum.Add(sum, t)
		}
	}
	return sum
}

var piValue = func() *big.Float {
	a := newF().Mul(newF().SetInt64(16), arctanInv(5))
	b := newF().Mul(newF().SetInt64(4), arctanInv(239))
	return a.Sub(a, b)
}()

// pi by Machin's formula: 16 atan(1/5) - 4 atan(1/239), computed once (a copy)
func pi() *big.Float { return newF().Set(piValue) }

// sin by its Taylor series; |x| <= pi/2 here
func sin(x *big.Float) *big.Float {
	x2 := newF().Mul(x, x)
	sum := newF().Set(x)
	term := newF().Set(x)
	eps := newF().SetMantExp(newF().SetInt64(1), -prec-8)
	for k := int64(1); ; k++ {
		term.Mul(term, x2)
		term.Quo(term, newF().SetInt64((2*k)*(2*k+1)))
		if term.Sign() == 0 || newF().Abs(term).Cmp(eps) < 0 {
			break
		}
		if k%2 == 1 {
			sum.Sub(sum, term)
		} else {
			sum.Add(sum, term)
		}
	}
	return sum
}

// round32 rounds an exact value to binary32 with the MPU rules (11 3.4): nearest even with an
// unbounded exponent, then a result below 2^-126 is flushed to a zero of the same sign. A zero
// keeps the sign big.Float gives it (IEEE rules for exact sums)
func round32(x *big.Float) uint32 {
	r := new(big.Float).SetPrec(24).SetMode(big.ToNearestEven).Set(x)
	minNormal := new(big.Float).SetMantExp(big.NewFloat(1), -126)
	if r.Sign() == 0 || new(big.Float).Abs(r).Cmp(minNormal) < 0 {
		if r.Signbit() {
			return 0x8000_0000
		}
		return 0
	}
	f, _ := r.Float32()
	return math.Float32bits(f)
}

func exact(bits uint32) *big.Float {
	return newF().SetFloat64(float64(math.Float32frombits(bits)))
}

// table returns T[k] = sin(k * pi / 2048) correctly rounded, k = 0 to 1,024
func table() []uint32 {
	p := pi()
	tab := make([]uint32, entries)
	for k := range tab {
		x := newF().Mul(p, newF().SetInt64(int64(k)))
		x.Quo(x, newF().SetInt64(2*intervals))
		tab[k] = round32(sin(x))
	}
	return tab
}

// invTwoPi returns 1 / 2pi rounded to binary32
func invTwoPi() uint32 {
	p := pi()
	return round32(newF().Quo(newF().SetInt64(1), p.Mul(p, newF().SetInt64(2))))
}

// --- the reference model of fsin / fcos (11 3.5.1) ---

var invTwoPiBits = invTwoPi()

func isNaN(a uint32) bool { return a&0x7F80_0000 == 0x7F80_0000 && a&0x007F_FFFF != 0 }
func isInf(a uint32) bool { return a&0x7FFF_FFFF == 0x7F80_0000 }

func floor(x *big.Float) *big.Float {
	i, acc := x.Int(nil) // truncates toward zero
	f := newF().SetInt(i)
	if acc == big.Above { // x < 0 and not whole: truncation went up
		f.Sub(f, newF().SetInt64(1))
	}
	return f
}

// frac returns round32(x - floor(x)) for a binary32 x, with u = 1 read as 0 (step 2)
func frac(x uint32) uint32 {
	v := exact(x)
	u := round32(newF().Sub(v, floor(v)))
	if u == math.Float32bits(1) {
		u = 0
	}
	return u &^ 0x8000_0000 // 0 <= u: a zero difference is +0
}

// fromTurns runs steps 3 to 6 from u in [0, 1)
func fromTurns(tab []uint32, uf float32) uint32 {
	p := newF().Mul(exact(math.Float32bits(uf)), newF().SetInt64(4*intervals)) // exact
	i, _ := p.Int64()                                                          // floor: p >= 0
	f := newF().Sub(p, newF().SetInt64(i))                                     // exact
	q, j := i>>10, i&(intervals-1)

	var base, other uint32
	if q&1 == 0 {
		base, other = tab[j], tab[j+1]
	} else {
		base, other = tab[intervals-j], tab[intervals-1-j]
	}
	d := round32(newF().Sub(exact(other), exact(base)))
	v := round32(newF().Add(newF().Mul(f, exact(d)), exact(base)))
	if q >= 2 {
		v ^= 0x8000_0000
	}
	return v
}

// model returns fsin(a) (or fcos(a)) as bits and whether NV is set
func model(tab []uint32, a uint32, cos bool) (uint32, bool) {
	if isNaN(a) || isInf(a) {
		return canonicalNaN, true
	}
	if a&0x7F80_0000 == 0 {
		a &= 0x8000_0000 // a subnormal input reads as a zero of the same sign
	}
	t := round32(newF().Mul(exact(a), exact(invTwoPiBits)))
	if cos {
		t = round32(newF().Add(exact(t), newF().SetFloat64(0.25)))
	}
	u := frac(t)
	return fromTurns(tab, math.Float32frombits(u)), false
}

// --- vectors ---

// inputs returns the vector inputs: special values, a grid over a few turns, and pseudo-random bit
// patterns over every exponent (a fixed LCG, so the file never changes)
func inputs() []uint32 {
	in := []uint32{
		0x0000_0000, 0x8000_0000, 0x0000_0001, 0x8000_0001, 0x0080_0000, 0x8080_0000,
		0x7F80_0000, 0xFF80_0000, 0x7FC0_0000, 0x7F80_0001, 0xFFC1_2345,
		0x7F7F_FFFF, 0xFF7F_FFFF, 0x4B80_0000, 0xCB80_0000, 0x4B7F_FFFF,
	}
	for k := -64; k <= 64; k++ {
		in = append(in, math.Float32bits(float32(k)*float32(math.Pi/16)))
	}
	for k := -200; k <= 200; k++ {
		in = append(in, math.Float32bits(float32(k)*0.0371))
	}
	seed := uint32(0x4E41_544F) // "NATO"
	for n := 0; n < 1500; n++ {
		seed = seed*1664525 + 1013904223
		// exponents 0x60 to 0x9F (about 2^-31 to 2^32): the useful range, plus the edges above
		e := 0x60 + (seed>>26)&0x3F
		seed = seed*1664525 + 1013904223
		in = append(in, (seed&0x8000_0000)|e<<23|(seed&0x007F_FFFF))
	}
	return in
}

func hex(v uint32) string {
	return fmt.Sprintf("0x%04X'%04X", v>>16, v&0xFFFF)
}

const banner = `/* -*- coding: utf-8 -*-
 * vim: filetype=cpp
 *
 * Generated by tools/n32sintab: do not edit.
 *
`

func renderTable(tab []uint32) string {
	var b strings.Builder
	b.WriteString(banner)
	b.WriteString(" * @brief\tVirtual Console - MPU sin table: T[k] = sin(k * pi / 2048), k = 0 to 1,024, binary32\n")
	b.WriteString(" *\t\tcorrectly rounded, and 1 / 2pi rounded to binary32 (11 3.5.1)\n */\n")
	b.WriteString("#pragma once\n\n#include <array>\n\n#include \"vc/types.h\"\n#include \"core/constants.h\"\n\n")
	b.WriteString("namespace vc::mpu {\n\n")
	fmt.Fprintf(&b, "constexpr u32 SIN_INV_2PI = %s;   // 1 / 2pi\n\n", hex(invTwoPi()))
	b.WriteString("constexpr std::array<u32, MPU_SIN_ENTRIES> MPU_SIN_TABLE = {\n")
	for k := 0; k < len(tab); k += 8 {
		b.WriteString("   ")
		for i := k; i < k+8 && i < len(tab); i++ {
			fmt.Fprintf(&b, " %s,", hex(tab[i]))
		}
		fmt.Fprintf(&b, "  // %d\n", k)
	}
	b.WriteString("};\n\n} // namespace vc::mpu\n")
	return b.String()
}

func renderVectors(tab []uint32) string {
	var b strings.Builder
	b.WriteString(banner)
	b.WriteString(" * @brief\tTests - MPU fsin / fcos reference vectors (11 3.5.1), computed with math/big\n */\n")
	b.WriteString("#pragma once\n\n#include <array>\n\n#include \"vc/types.h\"\n\n")
	b.WriteString("namespace vc::mpu::test {\n\n")
	b.WriteString("struct SinVector\n{\n    u32 a;\n    u32 sin;\n    u32 cos;\n    bool nv;\n};\n\n")
	in := inputs()
	fmt.Fprintf(&b, "constexpr std::array<SinVector, %d> SIN_VECTORS = {{\n", len(in))
	for _, a := range in {
		s, nv := model(tab, a, false)
		c, _ := model(tab, a, true)
		fmt.Fprintf(&b, "    { %s, %s, %s, %v },\n", hex(a), hex(s), hex(c), nv)
	}
	b.WriteString("}};\n\n} // namespace vc::mpu::test\n")
	return b.String()
}
