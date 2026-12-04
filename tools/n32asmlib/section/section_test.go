package section

import "testing"

// kind is a section kind as an assembler defines it
type kind string

func (k kind) String() string { return string(k) }
func (k kind) NoBits() bool   { return k == "bss" }

func TestManagerKinds(t *testing.T) {
	m := NewManager()
	if m.Current() != nil {
		t.Fatal("a new manager has no current section")
	}
	m.AddSection("p", kind("p"))
	m.AddSection("bss", kind("bss"))
	if err := m.SetSection("p"); err != nil {
		t.Fatal(err)
	}
	m.EmitWord(0x01020304)
	if got := m.Get("p").Data; len(got) != 4 || got[0] != 4 {
		t.Fatalf("p data = %v", got)
	}
	// a no-bits section grows without data
	b := m.Get("bss")
	b.Reserve(8)
	if b.Size != 8 || len(b.Data) != 0 {
		t.Fatalf("bss size %d, data %d bytes", b.Size, len(b.Data))
	}
	m.Get("p").Reserve(2)
	if len(m.Get("p").Data) != 6 {
		t.Fatalf("p reserve must zero-fill")
	}
	if all := m.All(); len(all) != 2 || all[0].Name != "p" {
		t.Fatalf("order: %v", all)
	}
}
