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
 *                off, declined or unsupported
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
      this.filling = null;
      this.shot = null;        // { bitmap, name } screenshot or fallback
      this.asked = false;
    }

    get hasGallery() { return !!this.cfg.gallery; }
    get hasScreenshot() { return !!(this.cfg.screenshot || this.cfg.fallback); }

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
      if (screenshot) {
        if (!this.shot) return null;
        return Object.assign(this._pixels(this.shot.bitmap, w, h, true),
                             { name: this.shot.name });
      }
      const img = this.ready.shift();
      this._fill();
      if (!img) return null;
      const out = Object.assign(this._pixels(img.bitmap, w, h, false),
                                { name: img.name });
      img.bitmap.close();
      return out;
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
.xss-prompt button:first-child { background: #2a4a7a; border-color: #4a7ac0; }`;

  function injectStyle() {
    if (document.getElementById('xss-style')) return;
    const st = document.createElement('style');
    st.id = 'xss-style';
    st.textContent = STYLE;
    document.head.appendChild(st);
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

      this.resizeObserver = new ResizeObserver(() => this._resize());
      this.resizeObserver.observe(this.el);

      this.ready = this._init();
    }

    async _init() {
      const c = this.config;
      this.manifest = await loadManifest(this.base);
      const pool = c.hacks || (c.hack ? [c.hack] : this.manifest.map((h) => h.name));
      this.pool = pool.slice();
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
    async load(name) {
      const gen = ++this.generation;
      this._teardown();
      this._clearOverlays();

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
      this.el.querySelectorAll('.xss-msg, .xss-picker').forEach((n) => n.remove());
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

  global.XScreenSaver = { mount, Player };
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', autoMount);
  } else {
    autoMount();
  }
})(window);
