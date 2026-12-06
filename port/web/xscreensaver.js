/* xscreensaver for the web: embeddable loader.
 *
 * Runs xscreensaver hacks, each compiled to its own WebAssembly module,
 * inside any element on any page.
 *
 * Simplest use, configured by attributes:
 *
 *   <div data-xscreensaver='{"hack": "substrate"}' style="height:400px"></div>
 *   <script src="https://example.com/xscreensaver/xscreensaver.js"></script>
 *
 * The data-xscreensaver value is either inline JSON or the URL of a JSON
 * file.  Or from script:
 *
 *   const ss = XScreenSaver.mount(element, config);
 *   ss.next(); ss.load('substrate'); ss.stop();
 *
 * Config (all optional):
 *   hack       "substrate"              run this one hack
 *   hacks      ["substrate", ...]       pool to pick from (default: all)
 *   shuffle    true                     random order (default true when
 *                                       more than one hack is listed)
 *   duration   60                       seconds per hack when cycling;
 *                                       0 = never change
 *   selector   true                     show a picker instead of starting
 *   settings   { "*": {...}, "substrate": {"-circle-percent": "50"} }
 *                                       per-hack resources or options,
 *                                       "*" applies to all hacks
 *   fps        false                    show the frame-rate overlay
 *   seed       0                        PRNG seed; 0 = random
 *   pixelRatio 1                        canvas pixels per CSS pixel;
 *                                       "device" = window.devicePixelRatio
 *   base       URL of the hack modules (default: hacks/ next to this file)
 *   images     where hacks that use pictures get them (decayscreen,
 *              glslideshow and ~25 others):
 *     gallery    ["a.jpg", ...] or "photos.json"   photos to show; must be
 *                same-origin or served with CORS headers.  A JSON file
 *                holds an array of URLs (or {"images": [...]}), resolved
 *                relative to the JSON file.
 *     screenshot false | "ask" | "tab"   "ask" offers a button that starts
 *                the browser's screen-capture prompt; "tab" does the same
 *                but suggests capturing this page.  One capture is taken,
 *                then the stream is stopped.  Default false.
 *     fallback   "desk.jpg"   used in place of a screenshot when capture is
 *                off, declined or unsupported.  Without one, a gallery
 *                photo stands in for the screenshot.
 */
(function (global) {
  'use strict';

  const scriptBase = (function () {
    const s = document.currentScript;
    if (s && s.src) return new URL('.', s.src).href;
    return new URL('.', location.href).href;
  })();

  const manifests = new Map();   // base -> Promise<string[]>
  const factories = new Map();   // module URL -> Promise<factory>

  /* hacks.json: [{name, title, kind, description, author, options}] */
  function loadManifest(base) {
    if (!manifests.has(base)) {
      manifests.set(base, fetch(base + 'hacks.json')
        .then((r) => (r.ok ? r.json() : []))
        .then((list) => list.map((h) => (typeof h === 'string' ? { name: h } : h)))
        .catch(() => []));
    }
    return manifests.get(base);
  }

  function loadFactory(url) {
    if (!factories.has(url)) {
      factories.set(url, import(url).then((m) => m.default));
    }
    return factories.get(url);
  }

  function toText(obj) {
    let out = '';
    for (const [k, v] of Object.entries(obj)) {
      const val = (v === true) ? 'True' : (v === false) ? 'False' : String(v);
      out += k.replace(/[\t\n]/g, '') + '\t' + val.replace(/[\t\n]/g, ' ') + '\n';
    }
    return out;
  }

  /* Supplies pictures to hacks.  Native xscreensaver runs
     xscreensaver-getimage, which grabs the desktop or picks a file; here
     the page configures a gallery and/or a one-time screen capture, and we
     keep decoded images ready so the hack can take one synchronously. */
  class ImageProvider {
    constructor(cfg, seed) {
      this.cfg = Object.assign({ gallery: null, screenshot: false,
                                 fallback: null }, cfg || {});
      this.seeded = !!seed;
      this.urls = null;        // gallery URLs, once resolved
      this.next = 0;           // next gallery index
      this.ready = [];         // [{ bitmap, name }]
      this.last = null;        // the last one taken, kept for reuse
      this.filling = null;
      this.shot = null;        // { bitmap, name } screenshot or fallback
      this.asked = false;
    }

    get hasGallery() { return !!this.cfg.gallery; }
    get hasScreenshot() {
      const g = this.cfg.gallery;
      return !!(this.cfg.screenshot || this.cfg.fallback ||
                (Array.isArray(g) ? g.length : g));
    }

    /* Resource defaults for hacks: the hack's own defaults still win. */
    baseSettings() {
      return { grabDesktopImages: this.hasScreenshot,
               chooseRandomImages: this.hasGallery };
    }

    async _resolveGallery() {
      if (this.urls) return this.urls;
      let g = this.cfg.gallery, base = location.href;
      if (typeof g === 'string') {
        base = new URL(g, location.href).href;
        try {
          const j = await (await fetch(base)).json();
          g = Array.isArray(j) ? j : (j.images || []);
        } catch (e) {
          console.warn('xscreensaver: could not read gallery ' + base, e);
          g = [];
        }
      }
      this.urls = (g || []).map((u) => new URL(u, base).href);
      if (!this.seeded) {
        for (let i = this.urls.length - 1; i > 0; i--) {
          const j = Math.floor(Math.random() * (i + 1));
          [this.urls[i], this.urls[j]] = [this.urls[j], this.urls[i]];
        }
      }
      return this.urls;
    }

    async _loadBitmap(url) {
      const r = await fetch(url, { mode: 'cors' });
      if (!r.ok) throw new Error(r.status + ' ' + r.statusText);
      return createImageBitmap(await r.blob());
    }

    /* Keep two gallery images decoded and waiting. */
    _fill() {
      if (this.filling || !this.hasGallery) return this.filling;
      this.filling = (async () => {
        const urls = await this._resolveGallery();
        let tries = 0;
        while (this.ready.length < 2 && urls.length && tries < urls.length) {
          const url = urls[this.next++ % urls.length];
          try {
            const bitmap = await this._loadBitmap(url);
            this.ready.push({ bitmap, name: decodeURIComponent(
              url.split('/').pop().split('?')[0]) });
            tries = 0;
          } catch (e) {
            console.warn('xscreensaver: could not load image ' + url +
                         ' (is it served with CORS headers?)', e);
            tries++;
          }
        }
        this.filling = null;
      })();
      return this.filling;
    }

    async _capture(player) {
      const mode = this.cfg.screenshot;
      if (!navigator.mediaDevices || !navigator.mediaDevices.getDisplayMedia)
        throw new Error('screen capture not supported');
      const tab = mode === 'tab';
      const stream = await navigator.mediaDevices.getDisplayMedia({
        video: tab ? { displaySurface: 'browser' } : true,
        audio: false,
        preferCurrentTab: tab,
        selfBrowserSurface: tab ? 'include' : 'exclude',
      });
      // Like X11 xscreensaver unmapping its window before grabbing: get
      // out of the way so the capture shows the page, not us.
      const vis = player.el.style.visibility;
      player.el.style.visibility = 'hidden';
      try {
        const video = document.createElement('video');
        video.muted = true;
        video.srcObject = stream;
        await video.play();
        await new Promise((r) => setTimeout(r, 300));
        return await createImageBitmap(video);
      } finally {
        stream.getTracks().forEach((t) => t.stop());
        player.el.style.visibility = vis;
      }
    }

    /* Called before starting a hack that uses images.  May ask the user
       (once) to allow screen capture. */
    async prepare(player) {
      const work = [this._fill()];
      if (this.cfg.screenshot && !this.shot && !this.asked) {
        this.asked = true;
        const ok = await player._prompt(
          this.cfg.screenshot === 'tab'
            ? 'This screen saver works on a picture of the page.'
            : 'This screen saver works on a picture of your screen.',
          'Allow screen capture', 'Skip');
        if (ok) {
          try {
            this.shot = { bitmap: await this._capture(player),
                          name: 'screenshot' };
          } catch (e) {
            console.warn('xscreensaver: screen capture unavailable:', e.message);
          }
        }
      }
      if (!this.shot && this.cfg.fallback) {
        try {
          const url = new URL(this.cfg.fallback, location.href).href;
          this.shot = { bitmap: await this._loadBitmap(url), name: 'fallback' };
        } catch (e) {
          console.warn('xscreensaver: could not load fallback image', e);
        }
      }
      await Promise.all(work);
    }

    _pixels(bitmap, w, h, cover) {
      const s = cover ? Math.max(w / bitmap.width, h / bitmap.height)
                      : Math.min(w / bitmap.width, h / bitmap.height, 1);
      const dw = cover ? w : Math.max(1, Math.round(bitmap.width * s));
      const dh = cover ? h : Math.max(1, Math.round(bitmap.height * s));
      const c = new OffscreenCanvas(dw, dh);
      const ctx = c.getContext('2d', { willReadFrequently: true });
      ctx.imageSmoothingQuality = 'high';
      if (cover) {
        const sw = bitmap.width * s, sh = bitmap.height * s;
        ctx.drawImage(bitmap, (w - sw) / 2, (h - sh) / 2, sw, sh);
      } else {
        ctx.drawImage(bitmap, 0, 0, dw, dh);
      }
      return { data: ctx.getImageData(0, 0, dw, dh).data, width: dw, height: dh };
    }

    /* Synchronous: called from inside the hack's frame. */
    take(screenshot, w, h) {
      if (screenshot && this.shot)
        return Object.assign(this._pixels(this.shot.bitmap, w, h, true),
                             { name: this.shot.name });
      /* No screen capture and no fallback: a gallery photo, filling the
         window as a screenshot would, stands in for one. */
      const cover = screenshot;
      /* Hacks that load several images at once (carousel, photopile,
         ...) take more in one frame than are decoded: give them the last
         one again rather than nothing, which would be color bars. */
      let img = this.ready.shift();
      this._fill();
      if (img) {
        if (this.last) this.last.bitmap.close();
        this.last = img;
      } else {
        img = this.last;
      }
      if (!img) return null;
      return Object.assign(this._pixels(img.bitmap, w, h, cover),
                           { name: img.name });
    }
  }

  function settingsText(config, name) {
    const all = Object.assign({},
      (config.settings && config.settings['*']) || {},
      (config.settings && config.settings[name]) || {});
    if (config.fps) all.doFPS = 'True';
    return toText(all);
  }

  const STYLE = `
.xss-root { position: relative; overflow: hidden; background: #000; }
.xss-root canvas { position: absolute; inset: 0; width: 100%; height: 100%;
  display: block; outline: none; }
.xss-msg { position: absolute; left: 0; right: 0; bottom: 0; padding: 4px 8px;
  font: 12px/1.4 monospace; color: #f66; background: rgba(0,0,0,.6); }
.xss-picker { position: absolute; inset: 0; overflow: auto; padding: 16px;
  background: rgba(0,0,0,.85); color: #ddd; font: 14px/1.4 sans-serif; }
.xss-picker h2 { margin: 0 0 12px; font-size: 16px; font-weight: 600; }
.xss-picker button { display: inline-block; margin: 0 8px 8px 0;
  padding: 6px 12px; border: 1px solid #555; border-radius: 4px;
  background: #222; color: #eee; font: inherit; cursor: pointer; }
.xss-picker button:hover { background: #333; border-color: #888; }
.xss-prompt { position: absolute; inset: 0; display: flex; flex-direction: column;
  align-items: center; justify-content: center; gap: 12px; padding: 16px;
  background: rgba(0,0,0,.85); color: #ddd; font: 14px/1.4 sans-serif;
  text-align: center; }
.xss-prompt div { display: flex; gap: 8px; }
.xss-prompt button { padding: 6px 14px; border: 1px solid #555; border-radius: 4px;
  background: #222; color: #eee; font: inherit; cursor: pointer; }
.xss-prompt button:first-child { background: #2a4a7a; border-color: #4a7ac0; }
.xss-controls { position: absolute; top: 8px; right: 8px; display: flex; gap: 4px;
  opacity: 0; transition: opacity .3s; z-index: 2; }
.xss-root.xss-active .xss-controls, .xss-controls:focus-within { opacity: 1; }
.xss-controls button, .xss-settings button { padding: 4px 10px; border: 1px solid #555;
  border-radius: 4px; background: rgba(20,20,20,.85); color: #eee;
  font: 13px/1.4 sans-serif; cursor: pointer; }
.xss-settings { position: absolute; inset: 0; overflow: auto; z-index: 3;
  padding: 16px; background: rgba(0,0,0,.9); color: #ddd;
  font: 13px/1.4 sans-serif; }
.xss-settings h2 { margin: 0; font-size: 16px; font-weight: 600; }
.xss-settings .xss-author { margin: 0 0 8px; color: #999; font-size: 12px; }
.xss-settings .xss-desc { margin: 0 0 12px; color: #bbb; max-width: 60em; }
.xss-settings form { display: grid; grid-template-columns: max-content 1fr;
  gap: 8px 12px; align-items: center; max-width: 36em; }
.xss-settings label { color: #ccc; }
.xss-settings .xss-range { display: flex; align-items: center; gap: 6px;
  color: #888; font-size: 11px; }
.xss-settings .xss-range input { flex: 1; }
.xss-settings input[type=text], .xss-settings input[type=number],
.xss-settings select { background: #222; color: #eee; border: 1px solid #555;
  border-radius: 3px; padding: 2px 4px; font: inherit; }
.xss-settings .xss-buttons { display: flex; gap: 8px; margin-top: 16px; }
.xss-settings .xss-buttons button:last-child { background: #2a4a7a; border-color: #4a7ac0; }
.xss-lock { position: absolute; inset: 0; z-index: 4; display: flex;
  align-items: center; justify-content: center; }
.xss-lock form { min-width: 280px; padding: 20px 24px; border: 1px solid #666;
  background: #1c1c1c; color: #ddd; font: 14px/1.4 sans-serif;
  box-shadow: 0 8px 32px rgba(0,0,0,.6); display: flex; flex-direction: column; gap: 10px; }
.xss-lock h2 { margin: 0; font-size: 18px; font-weight: 600; color: #fff; }
.xss-lock .xss-sub { margin: 0; color: #999; font-size: 12px; }
.xss-lock label { display: grid; grid-template-columns: 6em 1fr; align-items: center; gap: 8px; }
.xss-lock input { background: #000; color: #eee; border: 1px solid #555;
  padding: 4px 6px; font: inherit; }
.xss-lock .xss-timer { height: 4px; background: #333; }
.xss-lock .xss-timer div { height: 100%; background: #4a7ac0; width: 100%;
  transition: width linear; }
.xss-lock button { align-self: flex-end; padding: 4px 14px; border: 1px solid #4a7ac0;
  border-radius: 4px; background: #2a4a7a; color: #eee; font: inherit; cursor: pointer; }
.xss-idle { position: fixed; inset: 0; z-index: 2147483000; }`;

  function injectStyle() {
    if (document.getElementById('xss-style')) return;
    const st = document.createElement('style');
    st.id = 'xss-style';
    st.textContent = STYLE;
    document.head.appendChild(st);
  }

  const STORAGE_KEY = 'xscreensaver:settings';

  /* The settings dialog edits a hack's options from hacks.json.  Values are
     kept as the hack's command-line options ("-speed": "2"), the same form
     the `settings` config takes, and only those that differ from the
     defaults are stored. */

  function isInt(o) {
    return [o.low, o.high, o.default].every((v) => v === undefined || Number.isInteger(v));
  }

  // Slider position (0..1000) <-> option value.  "invert" sliders run from
  // high to low (a delay shown as a frame rate); "ratio" ones are
  // logarithmic so that 1.0 sits near the middle, as in xscreensaver-settings.
  function sliderToValue(o, pos) {
    let t = pos / 1000;
    if (o.convert === 'invert') t = 1 - t;
    let v = o.convert === 'ratio' && o.low > 0
      ? o.low * Math.pow(o.high / o.low, t)
      : o.low + (o.high - o.low) * t;
    return isInt(o) ? Math.round(v) : +v.toPrecision(3);
  }

  function valueToSlider(o, v) {
    let t = o.convert === 'ratio' && o.low > 0
      ? Math.log(v / o.low) / Math.log(o.high / o.low)
      : (v - o.low) / ((o.high - o.low) || 1);
    if (o.convert === 'invert') t = 1 - t;
    return Math.round(Math.min(1, Math.max(0, t)) * 1000);
  }

  function splitChoice(option) {
    if (!option) return null;
    const i = option.indexOf(' ');
    return i < 0 ? [option, true] : [option.slice(0, i), option.slice(i + 1)];
  }

  function el(tag, props, ...kids) {
    const e = document.createElement(tag);
    Object.assign(e, props || {});
    for (const k of kids) if (k != null) e.append(k);
    return e;
  }

  class Player {
    constructor(element, config) {
      injectStyle();
      this.el = element;
      this.config = Object.assign({ duration: 60, fps: false, seed: 0,
                                    pixelRatio: 1 }, config || {});
      this.base = new URL(this.config.base || 'hacks/', scriptBase).href;
      this.el.classList.add('xss-root');
      this.current = null;    // { name, mod, canvas, raf, timer }
      this.order = [];
      this.generation = 0;
      this.images = new ImageProvider(this.config.images, this.config.seed);

      if (this.config.remember) {
        try {
          const saved = JSON.parse(localStorage.getItem(STORAGE_KEY) || '{}');
          this.config.settings = Object.assign({}, this.config.settings, saved);
        } catch (e) { /* storage unavailable */ }
      }
      if (this.config.controls) this._addControls();
      if (this.config.lock) this._armLock();

      this.resizeObserver = new ResizeObserver(() => this._resize());
      this.resizeObserver.observe(this.el);

      this.ready = this._init();
    }

    async _init() {
      const c = this.config;
      this.manifest = await loadManifest(this.base);
      if (c.hack) c.hack = this.resolve(c.hack) || c.hack;
      const pool = c.hacks || (c.hack ? [c.hack] : this.manifest.map((h) => h.name));
      this.pool = pool.map((n) => this.resolve(n) || n);
      if (c.selector) return this.showPicker();
      if (c.hack) return this.load(c.hack);
      return this.next();
    }

    /* Starts the next hack in the cycle. */
    next() {
      if (!this.pool.length) return this._message('No hacks configured');
      if (!this.order.length) {
        this.order = this.pool.slice();
        const shuffle = this.config.shuffle ?? (this.pool.length > 1);
        if (shuffle) {
          for (let i = this.order.length - 1; i > 0; i--) {
            const j = Math.floor(Math.random() * (i + 1));
            [this.order[i], this.order[j]] = [this.order[j], this.order[i]];
          }
          // Avoid repeating the hack that is running now.
          if (this.current && this.order.length > 1 &&
              this.order[0] === this.current.name) {
            this.order.push(this.order.shift());
          }
        }
      }
      return this.load(this.order.shift());
    }

    /* Stops whatever is running and starts the named hack. */
    /* Finds a hack by name or title, ignoring case and punctuation, so
       "rd-bomb", "RD-Bomb" and "rdbomb" all work.  Returns the manifest
       name, or null. */
    resolve(name) {
      if (!name) return null;
      const m = this.manifest || [];
      if (m.some((h) => h.name === name)) return name;
      const norm = (s) => String(s || '').toLowerCase().replace(/[^a-z0-9]/g, '');
      const n = norm(name);
      const hit = m.find((h) => norm(h.name) === n || norm(h.title) === n);
      return hit ? hit.name : null;
    }

    async load(name) {
      const gen = ++this.generation;
      this._teardown();
      this._clearOverlays();

      const found = this.resolve(name);
      if (this.manifest && !found) {
        this.showPicker();
        return this._message('No screen saver called "' + name + '"');
      }
      name = found || name;

      const info = (this.manifest || []).find((h) => h.name === name) || {};
      if (info.images) {
        await this.images.prepare(this);
        if (gen !== this.generation) return;
      }

      const canvas = document.createElement('canvas');
      canvas.tabIndex = 0;
      this.el.appendChild(canvas);
      const [w, h] = this._size();
      canvas.width = w;
      canvas.height = h;

      let mod;
      try {
        const factory = await loadFactory(this.base + name + '.js');
        mod = await factory({
          canvas,
          locateFile: (f) => this.base + f,
          print: (s) => console.log(name + ': ' + s),
          printErr: (s) => console.warn(name + ': ' + s),
          xssLog: (s, err) => (err ? console.warn : console.log)(name + ': ' + s),
          xssFatal: (s) => this._message(name + ': ' + s),
          xssTakeImage: (shot, w, h) => this.images.take(shot, w, h),
        });
      } catch (e) {
        if (gen === this.generation) this._message('Could not load ' + name + ': ' + e);
        canvas.remove();
        return;
      }
      if (gen !== this.generation) { canvas.remove(); return; }

      const cur = { name, mod, canvas, raf: 0, timer: 0, due: 0, dead: false };
      this.current = cur;

      const base = mod.stringToNewUTF8(toText(this.images.baseSettings()));
      const settings = mod.stringToNewUTF8(settingsText(this.config, name));
      const seed = (this.config.seed >>> 0);
      if (this.config.testClock) mod._xss_test_clock(1);
      const ok = mod._xss_start(w, h, base, settings, seed);
      mod._free(base);
      mod._free(settings);
      if (!ok) { cur.dead = true; return; }

      this._bindInput(cur);
      if (this.config.manual) {
        this.el.dispatchEvent(new CustomEvent('xscreensaver:start', { detail: { name } }));
        return;
      }
      const step = (t) => {
        if (cur !== this.current || cur.dead) return;
        if (t >= cur.due) {
          const delay = mod._xss_frame();
          if (delay < 0) { cur.dead = true; return; }
          // The hack asks for `delay` microseconds between frames; never
          // run more than once per display frame.
          cur.due = t + delay / 1000;
        }
        cur.raf = requestAnimationFrame(step);
      };
      cur.raf = requestAnimationFrame(step);

      const d = +this.config.duration;
      if (d > 0 && this.pool.length > 1 && !this.config.hack) {
        cur.timer = setTimeout(() => this.next(), d * 1000);
      }
      this.el.dispatchEvent(new CustomEvent('xscreensaver:start', { detail: { name } }));
    }

    /* With `manual: true`, frames run only when asked: step(n) runs n
       frames and returns the last frame's delay (-1 if the hack died). */
    step(n = 1) {
      const cur = this.current;
      if (!cur || cur.dead) return -1;
      let delay = 0;
      for (let i = 0; i < n; i++) {
        delay = cur.mod._xss_frame();
        if (delay < 0) { cur.dead = true; break; }
      }
      return delay;
    }

    /* The current frame as RGBA rows, top row first.  Call it right after
       step(), before the browser presents the frame. */
    pixels() {
      const cur = this.current;
      if (!cur) return null;
      const gl = cur.canvas.getContext('webgl2');
      const w = cur.canvas.width, h = cur.canvas.height;
      const buf = new Uint8Array(w * h * 4);
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, buf);
      const out = new Uint8Array(w * h * 4);
      for (let y = 0; y < h; y++) {
        out.set(buf.subarray((h - 1 - y) * w * 4, (h - y) * w * 4), y * w * 4);
      }
      return { width: w, height: h, data: out };
    }

    showPicker() {
      this._teardown();
      this._clearOverlays();
      const p = document.createElement('div');
      p.className = 'xss-picker';
      const h = document.createElement('h2');
      h.textContent = 'Choose a screen saver';
      p.appendChild(h);
      for (const name of this.pool) {
        const info = this.manifest.find((h) => h.name === name) || {};
        const b = document.createElement('button');
        b.textContent = info.title || name;
        if (info.description) b.title = info.description;
        b.onclick = () => { this.config.hack = name; this.load(name); };
        p.appendChild(b);
      }
      this.el.appendChild(p);
    }

    /* Shows the settings dialog for a hack (default: the running one),
       filled in from `values` or the current settings.  Apply restarts the
       hack with the new settings. */
    showSettings(name, values) {
      name = name || (this.current && this.current.name) || this.config.hack;
      const info = (this.manifest || []).find((h) => h.name === name);
      if (!info) return;
      this._clearOverlays();
      const all = this.config.settings || {};
      const cur = Object.assign({}, values || all[name] || {});
      const panel = el('div', { className: 'xss-settings' });
      const form = el('form');
      const readers = [];

      for (const o of info.options || []) {
        const id = `xss-${name}-${o.id}-${readers.length}`;
        let input;
        if (o.type === 'number') {
          const v = o.option in cur ? +cur[o.option] : o.default;
          if (o.widget === 'slider') {
            input = el('input', { type: 'range', id, min: 0, max: 1000,
                                  value: valueToSlider(o, v) });
            readers.push(() => {
              const nv = sliderToValue(o, +input.value);
              return nv === sliderToValue(o, valueToSlider(o, o.default))
                ? [[o.option, null]] : [[o.option, String(nv)]];
            });
            form.append(el('label', { htmlFor: id, textContent: o.label }),
              el('div', { className: 'xss-range' },
                 el('span', { textContent: o.lowLabel || '' }), input,
                 el('span', { textContent: o.highLabel || '' })));
            continue;
          }
          input = el('input', { type: 'number', id, min: o.low, max: o.high,
                                step: isInt(o) ? 1 : 'any', value: v });
          readers.push(() => (+input.value === o.default
            ? [[o.option, null]] : [[o.option, input.value]]));
        } else if (o.type === 'boolean') {
          let v = o.default;
          if (o.optionSet && o.optionSet in cur) v = true;
          if (o.optionUnset && o.optionUnset in cur) v = false;
          input = el('input', { type: 'checkbox', id, checked: !!v });
          readers.push(() => {
            const out = [];
            if (o.optionSet) out.push([o.optionSet, input.checked && !o.default ? true : null]);
            if (o.optionUnset) out.push([o.optionUnset, !input.checked && o.default ? true : null]);
            return out;
          });
        } else if (o.type === 'select') {
          const parsed = o.choices.map((c) => splitChoice(c.option));
          const keys = [...new Set(parsed.filter(Boolean).map((p) => p[0]))];
          input = el('select', { id });
          let selected = 0;
          o.choices.forEach((c, i) => {
            input.append(el('option', { value: i, textContent: c.label }));
            const p = parsed[i];
            if (p && p[0] in cur && String(cur[p[0]]) === String(p[1])) selected = i;
          });
          input.value = selected;
          readers.push(() => {
            const out = keys.map((k) => [k, null]);
            const p = parsed[+input.value];
            if (p) out.push(p);
            return out;
          });
        } else if (o.type === 'string' || o.type === 'file') {
          if (!o.option) continue;
          input = el('input', { type: 'text', id, value: cur[o.option] || '' });
          readers.push(() => [[o.option, input.value || null]]);
        } else {
          continue;
        }
        form.append(el('label', { htmlFor: id, textContent: o.label }), input);
      }

      const close = () => panel.remove();
      const apply = () => {
        const next = Object.assign({}, cur);
        for (const read of readers) {
          for (const [k, v] of read()) {
            if (v === null) delete next[k]; else next[k] = v;
          }
        }
        this.config.settings = Object.assign({}, all, { [name]: next });
        if (this.config.remember) {
          try {
            const saved = JSON.parse(localStorage.getItem(STORAGE_KEY) || '{}');
            saved[name] = next;
            localStorage.setItem(STORAGE_KEY, JSON.stringify(saved));
          } catch (e) { /* storage unavailable */ }
        }
        close();
        this.load(name);
      };
      form.onsubmit = (e) => { e.preventDefault(); apply(); };

      const desc = (info.description || '').split('\n\n')[0];
      panel.append(
        el('h2', { textContent: info.title || name }),
        el('p', { className: 'xss-author', textContent: info.author || '' }),
        desc ? el('p', { className: 'xss-desc', textContent: desc }) : null,
        form,
        el('div', { className: 'xss-buttons' },
           el('button', { type: 'button', textContent: 'Defaults', onclick: () => this.showSettings(name, {}) }),
           el('button', { type: 'button', textContent: 'Cancel', onclick: close }),
           el('button', { type: 'button', textContent: 'Apply', onclick: apply })));
      this.el.appendChild(panel);
      const first = panel.querySelector('input, select, button');
      if (first) first.focus();
    }

    /* Buttons over the corner of the saver, shown while the pointer moves. */
    _addControls() {
      const bar = el('div', { className: 'xss-controls' },
        el('button', { type: 'button', textContent: 'Choose', title: 'Choose a screen saver',
                       onclick: () => this.showPicker() }),
        el('button', { type: 'button', textContent: 'Next', title: 'Next screen saver',
                       onclick: () => { this.config.hack = null; this.next(); } }),
        el('button', { type: 'button', textContent: 'Settings', title: 'Settings for this screen saver',
                       onclick: () => this.showSettings() }));
      this.el.appendChild(bar);
      let t = 0;
      this.el.addEventListener('pointermove', () => {
        this.el.classList.add('xss-active');
        clearTimeout(t);
        t = setTimeout(() => this.el.classList.remove('xss-active'), 2000);
      });
    }

    /* Cosmetic lock screen.  Any key or click on the saver shows an unlock
       dialog in the style of xscreensaver's; whatever is typed unlocks it.
       Nothing is checked, and the password field is never read: it is a
       look, not security.  Unlocking fires `xscreensaver:unlock` on the
       element; unless a listener calls preventDefault(), the saver stops.

       lock: true | { user: "name", title: "...", timeout: seconds } */
    _armLock() {
      const show = (e) => {
        if (this.locking || e.target.closest('.xss-controls, .xss-settings, .xss-picker')) return;
        e.preventDefault();
        e.stopPropagation();
        this.showLock();
      };
      this.el.addEventListener('keydown', show, true);
      this.el.addEventListener('pointerdown', show, true);
    }

    showLock() {
      if (this.locking) return;
      const opts = typeof this.config.lock === 'object' ? this.config.lock : {};
      const timeout = (opts.timeout || 30) * 1000;
      const pass = el('input', { type: 'password', autocomplete: 'off',
                                 name: 'xss-unlock', spellcheck: false });
      const bar = el('div');
      const form = el('form', {},
        el('h2', { textContent: opts.title || 'XScreenSaver' }),
        el('p', { className: 'xss-sub', textContent: 'This screen is locked.' }),
        el('label', {}, 'Username', el('input', { type: 'text', readOnly: true,
                                                  value: opts.user || 'user', tabIndex: -1 })),
        el('label', {}, 'Password', pass),
        el('div', { className: 'xss-timer' }, bar),
        el('button', { type: 'submit', textContent: 'Unlock' }));
      const dlg = el('div', { className: 'xss-lock' }, form);
      this.locking = dlg;

      const close = () => {
        clearTimeout(this.lockTimer);
        pass.value = '';
        dlg.remove();
        this.locking = null;
      };
      form.onsubmit = (e) => {
        e.preventDefault();
        close();
        const ev = new CustomEvent('xscreensaver:unlock', { cancelable: true });
        if (this.el.dispatchEvent(ev)) this.stop();
      };
      form.onkeydown = (e) => { if (e.key === 'Escape') close(); };
      this.el.appendChild(dlg);
      pass.focus();
      requestAnimationFrame(() => {
        bar.style.transitionDuration = timeout + 'ms';
        bar.style.width = '0%';
      });
      this.lockTimer = setTimeout(close, timeout);
    }

    stop() {
      this.generation++;
      this._teardown();
    }

    destroy() {
      this.stop();
      this.resizeObserver.disconnect();
      this._clearOverlays();
    }

    _size() {
      const r = this.el.getBoundingClientRect();
      const pr = this.config.pixelRatio === 'device'
        ? (global.devicePixelRatio || 1) : (+this.config.pixelRatio || 1);
      return [Math.max(1, Math.round(r.width * pr)),
              Math.max(1, Math.round(r.height * pr))];
    }

    _resize() {
      const cur = this.current;
      if (!cur || cur.dead) return;
      const [w, h] = this._size();
      if (w === cur.canvas.width && h === cur.canvas.height) return;
      cur.canvas.width = w;
      cur.canvas.height = h;
      cur.mod._xss_resize(w, h);
    }

    _bindInput(cur) {
      const c = cur.canvas;
      const xy = (e) => {
        const r = c.getBoundingClientRect();
        return [Math.round((e.clientX - r.left) * c.width / r.width),
                Math.round((e.clientY - r.top) * c.height / r.height)];
      };
      c.addEventListener('pointerdown', (e) => {
        c.focus();
        cur.mod._xss_event(0, ...xy(e), e.button + 1);
      });
      c.addEventListener('pointerup', (e) => cur.mod._xss_event(1, ...xy(e), e.button + 1));
      c.addEventListener('pointermove', (e) => cur.mod._xss_event(2, ...xy(e), 0));
      c.addEventListener('keydown', (e) => {
        if (e.key.length === 1) cur.mod._xss_event(3, 0, 0, e.key.charCodeAt(0));
      });
    }

    _teardown() {
      const cur = this.current;
      this.current = null;
      if (!cur) return;
      cancelAnimationFrame(cur.raf);
      clearTimeout(cur.timer);
      if (!cur.dead) {
        try { cur.mod._xss_stop(); } catch (e) { /* already dead */ }
      }
      // Free the GL context now rather than waiting for GC: browsers cap
      // the number of live WebGL contexts per page.
      const gl = cur.mod.ctx;
      const lose = gl && gl.getExtension && gl.getExtension('WEBGL_lose_context');
      if (lose) lose.loseContext();
      cur.canvas.remove();
    }

    _clearOverlays() {
      this.el.querySelectorAll('.xss-msg, .xss-picker, .xss-settings').forEach((n) => n.remove());
    }

    /* Resolves true or false from a two-button overlay. */
    _prompt(text, yes, no) {
      return new Promise((resolve) => {
        const p = document.createElement('div');
        p.className = 'xss-prompt';
        const t = document.createElement('p');
        t.textContent = text;
        const row = document.createElement('div');
        for (const [label, val] of [[yes, true], [no, false]]) {
          const b = document.createElement('button');
          b.textContent = label;
          b.onclick = () => { p.remove(); resolve(val); };
          row.appendChild(b);
        }
        p.append(t, row);
        this.el.appendChild(p);
      });
    }

    _message(text) {
      console.error(text);
      let m = this.el.querySelector('.xss-msg');
      if (!m) {
        m = document.createElement('div');
        m.className = 'xss-msg';
        this.el.appendChild(m);
      }
      m.textContent = text;
    }
  }

  async function configFromAttr(value) {
    const v = (value || '').trim();
    if (!v) return {};
    if (v.startsWith('{')) return JSON.parse(v);
    const r = await fetch(new URL(v, location.href));
    return r.json();
  }

  function mount(element, config) {
    if (typeof element === 'string') element = document.querySelector(element);
    return new Player(element, config);
  }

  async function autoMount() {
    for (const el of document.querySelectorAll('[data-xscreensaver]')) {
      if (el.xscreensaver) continue;
      try {
        el.xscreensaver = mount(el, await configFromAttr(el.dataset.xscreensaver));
      } catch (e) {
        console.error('xscreensaver: bad config', e);
      }
    }
  }

  /* Runs a saver over the whole page after `idle` seconds without input,
     like a desktop screen saver.  Input dismisses it, or with `lock` set,
     brings up the (cosmetic) unlock dialog first.  Returns a function
     that turns it off. */
  function idle(config) {
    config = Object.assign({ idle: 300 }, config || {});
    let timer = 0, player = null, box = null;
    const dismiss = () => {
      if (!player) return;
      player.destroy();
      box.remove();
      player = box = null;
    };
    const start = () => {
      box = el('div', { className: 'xss-idle' });
      document.body.appendChild(box);
      player = new Player(box, config);
      box.addEventListener('xscreensaver:unlock', (e) => {
        e.preventDefault();
        dismiss();
        arm();
      });
    };
    const arm = () => {
      clearTimeout(timer);
      if (!player) timer = setTimeout(start, config.idle * 1000);
    };
    const activity = (e) => {
      if (player && config.lock) {
        if (e.type === 'keydown' || e.type === 'pointerdown') player.showLock();
        return;
      }
      if (player) {
        // Ignore the small pointer jitter some devices report at rest.
        if (e.type === 'pointermove' && Math.abs(e.movementX) + Math.abs(e.movementY) < 4) return;
        dismiss();
      }
      if (!player) arm();
    };
    const events = ['pointermove', 'pointerdown', 'keydown', 'wheel', 'touchstart'];
    for (const t of events) document.addEventListener(t, activity, { passive: true });
    arm();
    return () => {
      clearTimeout(timer);
      dismiss();
      for (const t of events) document.removeEventListener(t, activity);
    };
  }

  global.XScreenSaver = { mount, idle, Player };
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', autoMount);
  } else {
    autoMount();
  }
})(window);
