# xscreensaver for the web

This directory holds the WebAssembly port. Upstream xscreensaver in
`../upstream/xscreensaver` is used read-only; everything here builds on top
of it.

## How it works

Each hack compiles to its own `<name>.js` + `<name>.wasm` module. A small
loader (`web/xscreensaver.js`) runs hacks inside any element on any page.

The C side reuses the path upstream already takes on Android:

| Piece | File | Role |
|---|---|---|
| Xlib on GL | `upstream/jwxyz/jwxyz-gl.c` | X11 drawing calls rendered with GLES 1 |
| GL 1.x on GLES | `upstream/jwxyz/jwzgles.c` | Old-style OpenGL for the GL hacks |
| Web host | `src/jwxyz-web.c` | Stands in for `jwxyz-android.c`: WebGL setup, Pixmaps as FBO textures, resources, events, entry points |
| Browser services | `src/library_xss.js` | Context creation, fonts and text through canvas 2D, logging |
| GLES 1 on WebGL 2 | Emscripten `LEGACY_GL_EMULATION` | Fixed-function GL emulated with shaders |

Xlib drawing goes straight to the GPU, as on Android. The shared code is
built with `-DHAVE_ANDROID` so upstream takes its mobile code paths; the
`include/android/log.h` shim and `src/web-prelude.h` fill the small gaps.

## Building

With the pinned toolchain in Docker:

```sh
docker build -t wasmss-build port
docker run --rm -v "$PWD":/src -w /src/port wasmss-build make -j"$(nproc)"
```

Or with a local [emsdk](https://emscripten.org/docs/getting_started/downloads.html)
at the same version (7.0.3):

```sh
cd port
make -j8            # all hacks
make substrate      # one hack
make DEBUG=1        # -O0, assertions
```

Output goes to `web/hacks/`. Serve `web/` with any static server, for
example `python3 -m http.server -d web`, then open `index.html`
(`?hack=substrate` runs one hack directly, `&seed=N` fixes the PRNG,
`&fps=1` shows the frame rate).

## Embedding

```html
<div style="height: 400px" data-xscreensaver='{"hacks": ["substrate"], "duration": 60}'></div>
<script src="https://your.host/xscreensaver/xscreensaver.js"></script>
```

`data-xscreensaver` is inline JSON or the URL of a JSON file. From script:
`const ss = XScreenSaver.mount(element, config)`, then `ss.next()`,
`ss.load(name)`, `ss.stop()`, `ss.destroy()`.

| Key | Default | Meaning |
|---|---|---|
| `hack` | | Run this one hack |
| `hacks` | all built | Pool to cycle through |
| `shuffle` | `true` if more than one | Random order |
| `duration` | `60` | Seconds per hack when cycling; `0` = never change |
| `selector` | `false` | Show a picker instead of starting |
| `settings` | `{}` | Per-hack settings: `{"*": {...}, "substrate": {"-circle-percent": "50"}}`. Keys are resource names (`circlePercent`) or the command-line options from the hack's man page (`-circle-percent`, `-wireframe`). `"*"` applies to all hacks. |
| `fps` | `false` | Frame-rate overlay |
| `seed` | `0` | PRNG seed; `0` = random. With a fixed seed, a hack makes the same random choices on every run. |
| `pixelRatio` | `1` | Canvas pixels per CSS pixel; `"device"` uses `devicePixelRatio` |
| `base` | `hacks/` next to the loader | Where the hack modules live |

The element fires `xscreensaver:start` with `detail.name` when a hack starts.

## Adding a hack

Add its name to `HACKS_X11` (for `hacks/*.c`) or `HACKS_GL` (for
`hacks/glx/*.c`) in the `Makefile`. Hacks with extra source files or
bundled images need a line of their own; see the comments there.

## Known gaps

- X11 GC functions other than `GXcopy` (`GXxor`, `GXinvert`, ...) are
  ignored: WebGL has no logic ops. About a dozen hacks use them.
- Screenshots, image galleries, bundled image assets and URL text sources
  are stubbed out; they arrive with the browser image provider.
- Emscripten's GL emulation spends many WebGL calls per draw on texture
  unit state. Fine for 2D hacks so far; a purpose-built GLES 1 layer may be
  worth it later for the heavier GL hacks.
