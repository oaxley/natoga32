# n32vscode

VS Code syntax highlighting for `n32asm` and `n32mpu` sources (`.s`, `.inc`, `.asm`).

Install, from this directory, then run "Developer: Reload Window":

```bash
npx @vscode/vsce package --allow-missing-repository --skip-license -o /tmp/n32vscode.vsix
code --install-extension /tmp/n32vscode.vsix --force
```

If another extension takes `.s` or `.inc` files, add to the workspace settings:

```json
"files.associations": { "*.s": "natoga32-asm", "*.inc": "natoga32-asm" }
```

The mnemonic lists in the grammar come from `tools/n32asm/internal/arch` and
`tools/n32mpu/internal/isa`: add new instructions to
`syntaxes/natoga32.tmLanguage.json` too.
