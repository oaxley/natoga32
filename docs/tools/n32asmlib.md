# n32asmlib

This page says what `n32asmlib` is: the assembler front end that `n32asm` and `n32mpu` share.

`tools/n32asmlib` is a Go module (`github.com/natoga32/n32asmlib`), not a command.
It holds what does not depend on the processor:

| Package | Content |
|---------|---------|
| `token`, `lexer` | Tokens and the lexer: comments, numbers, strings, operators |
| `preprocess` | `.include`, `.define`, `.equ`, `.if`, `.dup`, `.for`, macros |
| `symbol` | The symbol table |
| `section` | Sections; each tool defines its own section kinds |
| `ast` | Generic nodes: numbers, identifiers, operators, labels, directives, source locations |
| `expr` | The expression evaluator |
| `helpers` | Small shared functions |

So the two assemblers read comments, numbers, expressions, macros and `.include` the same way, and both include the SDK file `n32hw.inc`.
See [n32asm preprocessor](n32asm/preprocessor.md).

Each tool adds what is its own: `n32asm` the RISC-V operands and `%hi`, `%lo`, `%pcrel_*`; `n32mpu` the parallel moves and float literals.
Float literals are off by default in the lexer: `n32mpu` turns them on, `n32asm` does not.
`n32mpu` imports `n32asmlib` only, never `n32asm`.

The modules are linked by `tools/go.work`. Each tool's `go.mod` also has a `replace` to `../n32asmlib`, so it builds on its own.
Run the tests with `go test ./...` in `tools/n32asmlib`.

## See also

- [n32asm](n32asm/README.md)
- [n32mpu](n32mpu/README.md)
