# Demos

Small cartridges built on the [SDK](../docs/sdk/README.md). CMake builds them into `build/demos/<name>.n32` (target `demos`, part of the default build).

| Demo | Shows |
|------|-------|
| `text` | The text terminal: title, attributes (inverse, blink, palettes), a frame counter in decimal and hex, a log that scrolls |

Run one:

```sh
build/core/host/vchost build/demos/text.n32
```

## Layout

Each demo is `demos/<name>/main.s` and `demos/<name>/<name>.json`. Add the name to the `foreach` in `demos/CMakeLists.txt`.

The main file is called `main.s` and not `<name>.s`: n32asm looks for an included file in the directory of the including file first, so a `text.s` demo would include itself instead of the SDK `text.s`.

By hand:

```sh
n32asm demos/text/main.s -I sdk/include -I sdk/lib -B sdk/assets -f rscv -o text.rscv --sym text.sym
n32pack -o text.n32 text.json        # text.json next to text.rscv and text.sym
```
