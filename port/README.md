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
| jwxyz-gl fixes | `src/jwxyz-gl-fixes.c` | Replaces vtable entries of `jwxyz-gl.c`: `XFillPolygon` scan converted as the X server does (all shapes, both fill rules), `XPutImage` clipping at the left/top edges |
| Browser services | `src/library_xss.js` | Context creation, fonts and text through canvas 2D, logging |
| GLES 1 on WebGL 2 | `src/gles1-webgl2.c` | Fixed-function pipeline (matrices, lighting, materials, texture environments, fog, alpha test, clip planes) as generated shaders |

Hacks with their own GLSL shaders (`hacks/glx/glsl-utils.c`: klein,
hypertorus, hopffibration, ...) are built with `HAVE_GLSL`, as on Android,
and run their shaders directly on WebGL 2; `glUseProgram(0)` hands drawing
back to the fixed-function emulation.  WebGL has no logic ops, so
`GL_COLOR_LOGIC_OP` (X11 GC functions such as `GXxor`) is done in the
fragment shader, on a copy of the framebuffer taken before each such draw.

Xlib drawing goes straight to the GPU, as on Android. The shared code is
built with `-DHAVE_ANDROID` so upstream takes its mobile code paths; the
`include/android/log.h` shim and `src/web-prelude.h` fill the small gaps.

### X11 lines and arcs: the X server's own code

GPUs and X disagree about which pixels a line or arc covers, so Xlib lines
and arcs don't go to GL primitives.  `src/jwxyz-mi.c` replaces jwxyz's
`DrawLines`, `DrawSegments` and `draw_arc` (XDrawLine(s), XDrawSegments,
XDrawRectangle(s), XDrawArc(s), XFillArc(s)) and runs them through the
rasterizers of the X server the native reference uses:

- `third_party/xserver-mi/`: `mi/` from xorg-server 21.1.12, **copied
  unmodified** (miwideline, miarc, mifillarc, mizerarc, mizerline,
  mizerclip, midash; MIT/X11 licenses kept).  `shim/` holds one-line
  stand-ins for the server headers they include, all pointing at
  `shim/mi-shim.h`, which defines only the struct fields and GCOps the
  mi code uses.  To update, copy the new `mi/` files over these.
- `src/mi-glue.c`: the server side.  Fakes a drawable and GC from an
  `xss_mi_target`, and does what Xvfb's fb does for each request: zero-width
  lines with fb's Bresenham and default octant bias (and `miZeroClipLine`),
  wide and dashed lines with `miWideLine`/`miWideDash`, arcs with
  `miPolyArc`, filled arcs with `miPolyFillArc`.  Output is spans.
- `src/xss-mi.h`: the plain-C interface between the two sides (they can't
  share a translation unit: both define `GC`, `xArc`, ...).  To route
  another Xlib call through mi, add an entry point to `mi-glue.c` and call
  it from a vtable override in `jwxyz-mi.c`.
- `src/jwxyz-mi.c`: the Xlib side.  Collects spans as rectangles and hands
  them to jwxyz's `fill_rects`, so GC function, clip mask and colors work
  as for any other drawing.  It also gives new GCs X's defaults
  (`line_width` 0, font `fixed`; jwxyz uses 1 and none), and keeps
  order-dependent GC functions (`GXxor`, ...) exact: GL batches see the
  framebuffer as it was before the batch, so a batch is flushed before a
  pixel is drawn twice (for idempotent ones such as `GXor`, only when the
  second colour differs).

### Upstream code that only Android needs

The few upstream hacks whose `HAVE_ANDROID`/`HAVE_JWXYZ` code works
around problems the web port doesn't have are built from copies edited by
sed scripts in `src/hackfix/*.sed` (`SED_<hack>` in the `Makefile`; line
numbers are kept).  Mobile-only defaults that are a matter of taste
(`HAVE_MOBILE`: analogtv brightness, frame pacing) are left as upstream
has them.

`src/gles1-webgl2.c` defines the GLES 1-only functions and intercepts the
WebGL ones whose behavior differs (`glEnable`, `glDrawArrays`,
`glTexImage2D`, ...) with the linker's `--wrap`; the list is `WRAPPED_GL`
in the `Makefile`. It also drops redundant state changes, which keeps a
typical Xlib hack to a few dozen WebGL calls per frame.

Bundled images (`hacks/images/*.png`) are turned into headers with
upstream's `bin2c` at build time and decoded with
[stb_image](https://github.com/nothings/stb) (public domain,
`third_party/stb_image.h`).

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
| `images` | none | Image sources for hacks that load images (see below) |
| `controls` | `false` | Choose / Next / Settings buttons, shown while the pointer moves |
| `remember` | `false` | Keep changes made in the settings dialog in `localStorage` |
| `lock` | `false` | Cosmetic lock screen: `true` or `{"user", "title", "timeout"}` (see below) |
| `manual` | `false` | Don't animate; run frames with `player.step(n)` and read them with `player.pixels()` |
| `testClock` | `false` | Virtual clock: time advances only by the delay each frame asks for, or one 60 Hz frame if that is 0 (see Testing) |

The element fires `xscreensaver:start` with `detail.name` when a hack starts.

### Settings dialog

`ss.showSettings(name)` (or the Settings button with `controls: true`) opens
a dialog built from the hack's options in `hacks.json`: sliders, spin
boxes, checkboxes, menus and text fields, as in `xscreensaver-settings`.
Apply restarts the hack; only values that differ from the defaults are kept,
in the same `{"-option": "value"}` form as the `settings` config.

### Idle saver and lock screen

```js
XScreenSaver.idle({ idle: 300, hacks: ["substrate", "gears"], lock: true });
```

starts a saver over the whole page after 300 seconds without input; input
dismisses it. With `lock`, input first shows an unlock dialog in
xscreensaver's style instead. **It is only for show:** any password unlocks
it, and the password field is never read, stored or sent. On a mounted
saver, `lock` does the same and fires `xscreensaver:unlock` on the element
(call `preventDefault()` to keep the saver running). `lock-example.html`
shows both.

### Images

29 hacks load images, as the native `xscreensaver-getimage` does: either a
grab of the screen (decayscreen, distort, ...) or a picture from a folder
(glslideshow, carousel, ...). The manifest marks them with `"images": true`.
In the browser they get images from the `images` config:

```json
"images": {
  "gallery": ["photos/a.jpg", "photos/b.jpg"],
  "screenshot": "ask",
  "fallback": "photos/default.jpg"
}
```

- `gallery`: an array of image URLs, or the URL of a JSON array. Images
  from another origin need CORS headers. Shuffled unless `seed` is set.
- `screenshot`: `false` (never), `"ask"` (show a prompt the first time an
  image hack starts, then call `getDisplayMedia`), or `"tab"` (call it right
  away, preferring the current tab, so the hack melts the page it is on).
  Browsers allow screen capture only after a user gesture and with consent;
  if it is refused, the hack uses the fallback or, without one, a gallery
  photo cropped to fill the canvas.
- `fallback`: shown in place of a screenshot when there is none.

The demo page's gallery is `web/gallery/` (listed in `gallery.json`);
add or remove pictures there. The demo doesn't ask for screen capture
unless the URL has `?screenshot=ask` (or `tab`), so desktop hacks like
decayscreen work on those photos too. `web/test-images/` is for the tests.

Screenshots are cropped to cover the canvas; gallery images are fitted
inside it. `capture-test.html` is a demo of `"tab"` mode.

## Hack manifest

`make` also writes `web/hacks/hacks.json`, generated from upstream's
`hacks/config/*.xml` by `tools/gen-manifest.py`: each hack's title,
description, author, and its options (label, type, range, default, and the
`-option` it maps to), ready for a settings UI.

## Testing

`test/run.py` checks each hack in the browser against the stock upstream
build for X11, frame by frame:

```sh
sudo apt-get install xvfb libxt-dev libxmu-dev libxft-dev libxi-dev \
  libxrandr-dev libxinerama-dev libgl-dev libglu1-mesa-dev libgl1-mesa-dri \
  libgdk-pixbuf-2.0-dev libjpeg-dev libpng-dev
make                       # web build
test/run.py                # or: test/run.py substrate gears
```

- `test/build-native.sh` copies upstream to `build/native/src`, configures
  it, and builds the hacks unmodified, linked with `test/native-hooks.c`.
  Linker `--wrap`s give a fixed seed, a virtual clock, a fixed image, and
  write the window to a file after chosen frames. Native hacks run on Xvfb,
  with Mesa for the GL ones.
- The web side does the same through `test/harness.html`
  (`manual` + `testClock` + `seed`) in Chromium with SwiftShader.
- Frames are compared with SSIM on luma. Thresholds, frames, sizes and
  settings live in `test/hacks.json`. The report, with native, web and diff
  images side by side, is `build/test/report.html`.

Today the X11 hacks match native pixel for pixel; GL hacks differ only along
polygon edges (SSIM above 0.998).

## Which hacks are built

Every hack upstream builds natively, minus `tools/skip-hacks.txt`.
`tools/gen-hacklist.py` reads the link rules in upstream's
`hacks/Makefile.in` and `hacks/glx/Makefile.in` and writes
`build/hacklist.mk`: `HACKS_X11`, `HACKS_GL`, and `EXTRA_SRC_<name>` for
hacks built from several files. A new upstream hack is picked up
automatically. `make HACKS="a b"` builds a subset.

Upstream bugs that only bite in wasm get a header in `src/hackfix/`,
forced into that hack with `CFLAGS_<name>` in the Makefile.  Some take a
hack's native X11 path where its jwxyz-only code assumes a limitation the
web port doesn't have (cynosure's shadows, greynetic's stipples, which the
header emulates) or a pixel layout it doesn't have (binaryring,
binaryhorizon, boxfit, fireworkx: jwxyz pixels here are RGBA, X11's
0x00RRGGBB); each header says why.

`qsort` is wrapped with a stable merge sort (`src/stable-qsort.c`), as
glibc's: musl's reorders equal elements, which changed abstractile's
drawing order.

To check every hack against native, not only the curated list in
`test/hacks.json`: `test/run.py --all`. To check that every hack starts
and draws: run `test/run-wasm.js` over all of them and summarize with
`test/smoke-report.py`.

## Known gaps

- URL text sources (`-text-url`) and asset folders are stubbed out.
- GL lines are always 1 pixel wide (`glLineWidth` is capped by browsers);
  Xlib lines have their real width (see above).
- `GL_COMBINE` texture environments fall back to `GL_MODULATE`.
- Hacks that need a picture file's raw bytes (glitchpeg) are not built;
  see `tools/skip-hacks.txt`.
