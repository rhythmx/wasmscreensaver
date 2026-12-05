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

  function settingsText(config, name) {
    const all = Object.assign({},
      (config.settings && config.settings['*']) || {},
      (config.settings && config.settings[name]) || {});
    if (config.fps) all.doFPS = 'True';
    let out = '';
    for (const [k, v] of Object.entries(all)) {
      const val = (v === true) ? 'True' : (v === false) ? 'False' : String(v);
      out += k.replace(/[\t\n]/g, '') + '\t' + val.replace(/[\t\n]/g, ' ') + '\n';
    }
    return out;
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
.xss-picker button:hover { background: #333; border-color: #888; }`;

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
        });
      } catch (e) {
        if (gen === this.generation) this._message('Could not load ' + name + ': ' + e);
        canvas.remove();
        return;
      }
      if (gen !== this.generation) { canvas.remove(); return; }

      const cur = { name, mod, canvas, raf: 0, timer: 0, due: 0, dead: false };
      this.current = cur;

      const settings = mod.stringToNewUTF8(settingsText(this.config, name));
      const seed = (this.config.seed >>> 0);
      const ok = mod._xss_start(w, h, settings, seed);
      mod._free(settings);
      if (!ok) { cur.dead = true; return; }

      this._bindInput(cur);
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
