# Demos

Small cartridges built on the [SDK](../docs/sdk/README.md). CMake builds them into `build/demos/<name>.n32` (target `demos`, part of the default build).

| Demo | Shows |
|------|-------|
| `text` | The text terminal: title, attributes (inverse, blink, palettes), a frame counter in decimal and hex, a log that scrolls. The font and its palette are cartridge assets (`asset.s`) |
| `pad` | Pad 0 moves an 8 x 8 sprite: D-pad velocity with friction in 16.16 fixed point, held buttons in hex, a "pressed X" / "released X" line per edge, A puts the sprite at a random place (`input.s`, `oam.s`, `fixed.s`, `rand.s`, `thread.s`) |

Run one:

```sh
build/core/host/vchost build/demos/text.n32
```

## Layout

Each demo is `demos/<name>/main.s` and `demos/<name>/<name>.json`. Add the name to the `foreach` in `demos/CMakeLists.txt`.

CMake copies the manifest and the SDK font files (`sdk/assets/font8x8.bin`, `font.pal`) to `build/demos/`, so the asset paths of the manifest are plain file names.
It writes the asset ids of each demo to `build/demos/<name>/assets.inc` (`n32pack -inc`); the demo includes it with `.include "assets.inc"`.

The main file is called `main.s` and not `<name>.s`: n32asm looks for an included file in the directory of the including file first, so a `text.s` demo would include itself instead of the SDK `text.s`.

By hand:

```sh
cp demos/text/text.json sdk/assets/font8x8.bin sdk/assets/font.pal .
n32pack -inc assets.inc text.json
n32asm demos/text/main.s -I . -I sdk/include -I sdk/lib -f rscv -o text.rscv --sym text.sym
n32pack -o text.n32 text.json        # text.json next to text.rscv, text.sym and the font files
```
