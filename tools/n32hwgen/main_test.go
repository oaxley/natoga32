package main

import (
	"strings"
	"testing"
)

func TestParseRejects(t *testing.T) {
	cases := map[string]string{
		"bad name":      `{"groups":[{"title":"t","cxx":"u32","constants":[["lower","1",""]]}]}`,
		"bad value":     `{"groups":[{"title":"t","cxx":"u32","constants":[["A","1 + 2",""]]}]}`,
		"int too large": `{"groups":[{"title":"t","cxx":"int","constants":[["A","0x8000_0000",""]]}]}`,
		"too large":     `{"groups":[{"title":"t","cxx":"u32","constants":[["A","0x1_0000_0000",""]]}]}`,
		"twice":         `{"groups":[{"title":"t","cxx":"u32","constants":[["A","1",""],["A","2",""]]}]}`,
		"bad type":      `{"groups":[{"title":"t","cxx":"u64","constants":[]}]}`,
		"unknown key":   `{"groups":[],"extra":1}`,
		"short triple":  `{"groups":[{"title":"t","cxx":"u32","constants":[["A","1"]]}]}`,
	}
	for name, in := range cases {
		if _, err := parse([]byte(in)); err == nil {
			t.Errorf("%s: expected an error", name)
		}
	}
}

func TestRender(t *testing.T) {
	s, err := parse([]byte(`{"groups":[{"title":"Zones","ref":"05","cxx":"u32","go":true,
		"constants":[["MMAP_X","0x0040_0000","video"],["N","18_000_000",""]]}]}`))
	if err != nil {
		t.Fatal(err)
	}
	cxx := renderCxx(s)
	for _, want := range []string{"#pragma once", "constexpr u32    MMAP_X = 0x0040'0000;", "// video", "N      = 18'000'000;"} {
		if !strings.Contains(cxx, want) {
			t.Errorf("C++ output misses %q:\n%s", want, cxx)
		}
	}
	asm := renderAsm(s)
	for _, want := range []string{".ifndef N32HW_INC\n.define N32HW_INC\n", ".equ MMAP_X, 0x00400000", ".equ N,      18000000", "\n.endif\n"} {
		if !strings.Contains(asm, want) {
			t.Errorf("asm output misses %q:\n%s", want, asm)
		}
	}
	goSrc := renderGo(s, "packer")
	for _, want := range []string{"DO NOT EDIT", "package packer", "MMAP_X = 0x0040_0000"} {
		if !strings.Contains(goSrc, want) {
			t.Errorf("Go output misses %q:\n%s", want, goSrc)
		}
	}
}
