# n32asmlib

The assembler front end shared by the NATOGA32 assemblers (`n32asm` for the
RISC-V CPU, `n32mpu` for the MPU): tokens, lexer, preprocessor (macros,
`.include`, `.define`, `.if`, `.dup`, `.for`), symbol table, sections,
generic AST nodes and the expression evaluator.

Nothing here is specific to one processor. Each assembler adds its own:

- `%name` modifiers: `lexer.SetModifiers` / `preprocess.SetModifiers`
  (n32asm gives `lo`, `hi`, `pcrel_lo`, `pcrel_hi`);
- AST nodes: implement `ast.Expression` / `ast.Statement`
  (`AstNode`, `AstExpression` + `Pos`, or `AstStatement`);
- their evaluation: an `expr.Extension` given to `expr.Evaluator`;
- section kinds: any type with `String()` and `NoBits()` (`section.Kind`).

The modules are linked by `tools/go.work`; each tool's `go.mod` also has a
`replace` to `../n32asmlib` so that it builds on its own.

```bash
cd tools/n32asmlib && go test ./...
```
