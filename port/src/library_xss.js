// wasmscreensaver: JavaScript side of the jwxyz web host (jwxyz-web.c).
//
// Things the browser does for us that C can't: create the WebGL context,
// load and rasterize fonts with canvas 2D, and report logs and errors to the
// embedding page.
//
// Hooks the page can set on the module object (see web/xscreensaver.js):
//   Module.canvas        the <canvas> to draw into (required)
//   Module.xssLog(msg, isError)
//   Module.xssFatal(msg)

addToLibrary({
  $XSS: {
    fonts: [null],     // id -> { css, family, ascent, descent }
    measureCtx: null,

    ctx2d(w, h) {
      var c = (typeof OffscreenCanvas != 'undefined')
        ? new OffscreenCanvas(Math.max(1, w), Math.max(1, h))
        : Object.assign(document.createElement('canvas'),
                        { width: Math.max(1, w), height: Math.max(1, h) });
      return c.getContext('2d', { willReadFrequently: true });
    },

    measurer() {
      if (!XSS.measureCtx) XSS.measureCtx = XSS.ctx2d(1, 1);
      return XSS.measureCtx;
    },
  },

  xss_js_create_gl__deps: ['$Browser'],
  // gl: GL hacks get an alpha channel and a stencil buffer, as native GLX
  // visuals have: glplanet's day/night terminator and mirrorblob blend
  // with GL_DST_ALPHA, endgame and queens draw shadows and reflections
  // through the stencil.  gles1_opaque_alpha() makes each frame opaque
  // again before the page sees it.  X11 hacks stay RGB, no stencil.
  xss_js_create_gl: (gl) => {
    var canvas = Module['canvas'];
    if (!canvas) return 0;
    var ctx = Browser.createContext(canvas, /*useWebGL*/ true,
                                    /*setInModule*/ true, {
      alpha: !!gl,
      antialias: false,
      depth: true,
      stencil: !!gl,
      premultipliedAlpha: false,
      preserveDrawingBuffer: false,
      powerPreference: 'default',
    });
    return ctx ? 1 : 0;
  },

  xss_js_log: (errorP, msg) => {
    var s = UTF8ToString(msg);
    if (Module['xssLog']) Module['xssLog'](s, !!errorP);
    else if (errorP) console.error(s);
    else console.log(s);
  },

  xss_js_fatal: (msg) => {
    var s = UTF8ToString(msg);
    if (Module['xssFatal']) Module['xssFatal'](s);
    else console.error('xscreensaver: ' + s);
  },

  // traits/mask use JWXYZ_STYLE_* bits: 1 bold, 2 italic, 4 monospace.
  // nameType: 0 family (from an XLFD), 1 native face name, 2 random.
  xss_js_load_font: (traits, mask, namePtr, nameType, size,
                     ascentRet, descentRet) => {
    var name = UTF8ToString(namePtr);
    var bold = !!(traits & 1), italic = !!(traits & 2), mono = !!(traits & 4);

    var family;
    if (nameType == 2) {
      var pool = mono ? ['monospace', 'Courier New', 'Menlo', 'Consolas']
                      : ['sans-serif', 'serif', 'Georgia', 'Helvetica',
                         'Times New Roman', 'Verdana', 'monospace'];
      family = pool[Math.floor(Math.random() * pool.length)];
    } else if (nameType == 1) {
      // Native face names look like "Helvetica Bold" or "Courier-Oblique".
      var m = name.replace(/-/g, ' ');
      if (/\bbold\b/i.test(m)) bold = true;
      if (/\b(italic|oblique)\b/i.test(m)) italic = true;
      family = m.replace(/\b(bold|italic|oblique|regular|medium)\b/ig, '')
                .trim() || 'sans-serif';
    } else {
      family = name || (mono ? 'monospace' : 'sans-serif');
    }
    if (/^(courier|fixed|monospace)$/i.test(family)) family = 'monospace';
    else if (/^(helvetica|arial)$/i.test(family)) family = 'sans-serif';
    else if (/^times$/i.test(family)) family = 'serif';

    // `size` is in points (jwxyz parses "sans-serif 24" and XLFD point
    // sizes as points).  Native X11 (Xft) draws them at 96 DPI, as CSS
    // does: 24 pt is 32 pixels.
    var px = Math.max(1, Math.round(size * 96 / 72));
    var generic = /^(serif|sans-serif|monospace|cursive|fantasy)$/.test(family);
    var css = (italic ? 'italic ' : '') + (bold ? 'bold ' : '') + px + 'px ' +
              (generic ? family : '"' + family + '", ' +
                                  (mono ? 'monospace' : 'sans-serif'));

    var ctx = XSS.measurer();
    ctx.font = css;
    var tm = ctx.measureText('Mgjy|');
    var ascent = Math.ceil(tm.fontBoundingBoxAscent ?? px * 0.8);
    var descent = Math.ceil(tm.fontBoundingBoxDescent ?? px * 0.2);

    HEAP32[ascentRet >> 2] = ascent;
    HEAP32[descentRet >> 2] = descent;
    XSS.fonts.push({ css, family, ascent, descent });
    return XSS.fonts.length - 1;
  },

  xss_js_font_family__deps: ['$stringToNewUTF8'],
  xss_js_font_family: (id) => {
    var f = XSS.fonts[id];
    return stringToNewUTF8(f ? f.family : '');
  },

  xss_js_release_font: (id) => {
    if (id > 0 && id < XSS.fonts.length) XSS.fonts[id] = null;
  },

  // Writes lbearing, rbearing, width, ascent, descent to metricsRet.
  // If renderP, returns a malloc'd (rbearing-lbearing) x (ascent+descent)
  // RGBA buffer of white text on transparent, as jwxyz-common.c expects.
  xss_js_render_text__deps: ['malloc'],
  xss_js_render_text: (id, strPtr, antialiasP, renderP, metricsRet) => {
    var f = XSS.fonts[id];
    var m = metricsRet >> 2;
    if (!f) {
      for (var i = 0; i < 5; i++) HEAP32[m + i] = 0;
      return 0;
    }
    var text = UTF8ToString(strPtr);
    var ctx = XSS.measurer();
    ctx.font = f.css;
    var tm = ctx.measureText(text);
    var lbearing = Math.floor(-tm.actualBoundingBoxLeft);
    var rbearing = Math.ceil(tm.actualBoundingBoxRight);
    var ascent = Math.ceil(tm.actualBoundingBoxAscent);
    var descent = Math.ceil(tm.actualBoundingBoxDescent);
    var width = Math.round(tm.width);
    if (rbearing < lbearing) rbearing = lbearing;
    if (ascent + descent < 0) descent = -ascent;
    HEAP32[m + 0] = lbearing;
    HEAP32[m + 1] = rbearing;
    HEAP32[m + 2] = width;
    HEAP32[m + 3] = ascent;
    HEAP32[m + 4] = descent;

    var w = rbearing - lbearing, h = ascent + descent;
    if (!renderP || w <= 0 || h <= 0) return 0;

    var c = XSS.ctx2d(w, h);
    c.clearRect(0, 0, w, h);
    c.font = f.css;
    c.fillStyle = '#fff';
    c.textBaseline = 'alphabetic';
    c.fillText(text, -lbearing, ascent);
    var px = c.getImageData(0, 0, w, h).data;
    // jwxyz_draw_string takes the green channel as the text's coverage,
    // as from a premultiplied bitmap.  getImageData is unpremultiplied:
    // its edge pixels are white at partial alpha, whose green of 255 made
    // every antialiased edge solid (thick, jagged text).  Use the alpha.
    for (var i = 0; i < px.length; i += 4)
      px[i] = px[i + 1] = px[i + 2] = px[i + 3];
    if (!antialiasP) {
      // Canvas text is always antialiased; threshold it for X11-style
      // non-antialiased output.
      for (var i = 0; i < px.length; i += 4) {
        var on = px[i + 1] >= 128 ? 255 : 0;
        px[i] = px[i + 1] = px[i + 2] = px[i + 3] = on;
      }
    }
    var ptr = _malloc(px.length);
    HEAPU8.set(px, ptr);
    return ptr;
  },

  xss_js_unicode_name: (uc) => 0,

  // Hands the next ready image to grabclient (see jwxyz_draw_random_image).
  // The page's provider returns { data: Uint8ClampedArray RGBA, width,
  // height, name } already scaled to fit w x h, or null if none is ready.
  xss_js_take_image__deps: ['malloc', '$stringToNewUTF8'],
  xss_js_take_image: (screenshotP, w, h, wRet, hRet, nameRet) => {
    var take = Module['xssTakeImage'];
    var img = take ? take(!!screenshotP, w, h) : null;
    if (!img || !img.width || !img.height) return 0;
    var ptr = _malloc(img.data.length);
    HEAPU8.set(img.data, ptr);
    HEAP32[wRet >> 2] = img.width;
    HEAP32[hRet >> 2] = img.height;
    HEAPU32[nameRet >> 2] = stringToNewUTF8(img.name || 'image');
    return ptr;
  },
});
