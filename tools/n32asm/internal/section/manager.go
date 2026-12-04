// Sections of the NATOGA32 RISC-V assembler: the generic section manager of
// n32asmlib/section with the five RISC-V sections (.text, .data, .bss, .rom,
// .rodata).
//
// This source file is subject to the MIT License
// that is bundled with this package in the file LICENSE.txt.
package section

import libsection "github.com/natoga32/n32asmlib/section"

// Generic types, shared with the other assemblers
type Section = libsection.Section

// Manager is the generic section manager, with the RISC-V base addresses
type Manager struct {
	*libsection.Manager
}

// NewSection creates a new section with the given name and type
func NewSection(name string, typ SectionType) *Section {
	return libsection.NewSection(name, typ)
}

// SectionType represents the type of section
type SectionType int

const (
	SectionText   SectionType = iota // Executable code
	SectionData                      // Initialized data
	SectionBss                       // Uninitialized data
	SectionRom                       // ROM section code+data
	SectionRodata                    // Read-only data
)

// String returns the string representation of a section type
func (t SectionType) String() string {
	names := [...]string{
		SectionText:   ".text",
		SectionData:   ".data",
		SectionBss:    ".bss",
		SectionRom:    ".rom",
		SectionRodata: ".rodata",
	}
	if int(t) < len(names) {
		return names[t]
	}
	return ".unknown"
}

// NoBits is true for .bss: it reserves space without data
func (t SectionType) NoBits() bool {
	return t == SectionBss
}

// NewManager creates a new section manager with the RISC-V sections,
// starting in .text
func NewManager() *Manager {
	m := &Manager{libsection.NewManager()}
	m.AddSection(SectionText.String(), SectionText)
	m.AddSection(SectionData.String(), SectionData)
	m.AddSection(SectionBss.String(), SectionBss)
	m.AddSection(SectionRom.String(), SectionRom)
	m.AddSection(SectionRodata.String(), SectionRodata)
	_ = m.SetSection(SectionText.String())
	return m
}

// SetBaseAddresses sets base addresses for all sections of m
// This should be called after all code/data has been emitted
func (m *Manager) SetBaseAddresses(textBase, dataBase, bssBase, rombase, rodataBase int64) {
	bases := []struct {
		typ  SectionType
		base int64
	}{
		{SectionText, textBase},
		{SectionData, dataBase},
		{SectionBss, bssBase},
		{SectionRom, rombase},
		{SectionRodata, rodataBase},
	}
	for _, b := range bases {
		if sec := m.Get(b.typ.String()); sec != nil {
			sec.BaseAddr = b.base
		}
	}
}
