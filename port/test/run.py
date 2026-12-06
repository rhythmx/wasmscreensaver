#!/usr/bin/env python3
"""Compares the web build of each hack against the stock native build.

Both sides run with the same seed, a virtual clock (each frame takes exactly
the delay the hack asks for), and the same test image for hacks that load
images.  Frames listed in test/hacks.json are captured on both sides and
compared with SSIM (structural similarity) on luma; a hack passes when every
frame scores at least its min_ssim.

    test/run.py [hack ...]       # default: every hack in test/hacks.json

Needs: the web build (make), the native build (test/build-native.sh, run
automatically), Xvfb, node with Playwright, Python with numpy and Pillow.
Writes build/test/report.html and frames under build/test/.
"""

import argparse
import functools
import http.server
import json
import os
import shutil
import subprocess
import sys
import threading
import time

import numpy as np
from PIL import Image

PORT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(PORT_DIR, 'build', 'test')
NATIVE_BIN = os.path.join(PORT_DIR, 'build', 'native', 'bin')


# ---------------------------------------------------------------- metrics

def luma(img):
    a = np.asarray(img.convert('RGB'), dtype=np.float64)
    return a[..., 0] * 0.299 + a[..., 1] * 0.587 + a[..., 2] * 0.114


def gaussian_blur(a, sigma=1.5, radius=5):
    x = np.arange(-radius, radius + 1)
    k = np.exp(-(x * x) / (2 * sigma * sigma))
    k /= k.sum()
    a = np.apply_along_axis(lambda r: np.convolve(r, k, mode='same'), 0, a)
    return np.apply_along_axis(lambda r: np.convolve(r, k, mode='same'), 1, a)


def ssim(a, b):
    """Mean SSIM (Wang et al. 2004) of two luma arrays, 0..1."""
    c1, c2 = (0.01 * 255) ** 2, (0.03 * 255) ** 2
    mu_a, mu_b = gaussian_blur(a), gaussian_blur(b)
    var_a = gaussian_blur(a * a) - mu_a * mu_a
    var_b = gaussian_blur(b * b) - mu_b * mu_b
    cov = gaussian_blur(a * b) - mu_a * mu_b
    m = ((2 * mu_a * mu_b + c1) * (2 * cov + c2)) / \
        ((mu_a ** 2 + mu_b ** 2 + c1) * (var_a + var_b + c2))
    return float(m.mean())


def diff_image(a, b):
    d = np.abs(np.asarray(a.convert('RGB'), dtype=np.int16) -
               np.asarray(b.convert('RGB'), dtype=np.int16)).max(axis=2)
    d = np.clip(d * 4, 0, 255).astype(np.uint8)
    return Image.fromarray(d, 'L')


# ---------------------------------------------------------------- setup

IMAGE_SETTINGS = {'grabDesktopImages': 'False', 'chooseRandomImages': 'True'}


def load_config(every=False):
    """Tests from test/hacks.json; with every=True, also every other hack
    in the web manifest, with default settings (survey mode)."""
    with open(os.path.join(PORT_DIR, 'test', 'hacks.json')) as f:
        cfg = json.load(f)
    hacks = dict(cfg['hacks'])
    if every:
        with open(os.path.join(PORT_DIR, 'web', 'hacks', 'hacks.json')) as f:
            for h in json.load(f):
                if h['name'] not in hacks:
                    hacks[h['name']] = ({'settings': dict(IMAGE_SETTINGS)}
                                        if h.get('images') else {})
    tests = []
    for name, opts in hacks.items():
        t = dict(cfg['defaults'])
        t.update(opts)
        t['hack'] = name
        t['seed'] = t.get('seed', cfg['seed'])
        t['width'], t['height'] = t.get('size', cfg['size'])
        tests.append(t)
    return tests


def make_test_image(w, h):
    """The image given to image-loading hacks on both sides: window-sized,
    so neither side scales it."""
    src = Image.open(os.path.join(PORT_DIR, 'web', 'test-images', 'rings.jpg'))
    img = src.convert('RGB').resize((w, h), Image.LANCZOS)
    base = os.path.join(OUT_DIR, f'image-{w}x{h}')
    img.save(base + '.png')
    img.save(base + '.ppm')
    return base


class Xvfb:
    def __init__(self):
        self.proc = None

    def __enter__(self):
        if os.environ.get('DISPLAY'):
            return os.environ['DISPLAY']
        for n in range(90, 110):
            if not os.path.exists(f'/tmp/.X{n}-lock'):
                break
        self.proc = subprocess.Popen(
            ['Xvfb', f':{n}', '-screen', '0', '1280x1024x24', '-nolisten', 'tcp'],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(50):
            if os.path.exists(f'/tmp/.X11-unix/X{n}'):
                break
            time.sleep(0.1)
        return f':{n}'

    def __exit__(self, *a):
        if self.proc:
            self.proc.terminate()
            self.proc.wait()


class Server:
    """Serves port/ so the harness can load ../web/."""

    def __enter__(self):
        handler = functools.partial(QuietHandler, directory=PORT_DIR)
        self.httpd = http.server.ThreadingHTTPServer(('127.0.0.1', 0), handler)
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()
        return f'http://127.0.0.1:{self.httpd.server_address[1]}/'

    def __exit__(self, *a):
        self.httpd.shutdown()


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


# ---------------------------------------------------------------- runs

def run_native(t, display, image):
    out = os.path.join(OUT_DIR, 'native', t['hack'])
    env = dict(os.environ, DISPLAY=display, XSS_SEED=str(t['seed']),
               XSS_FRAMES=','.join(map(str, t['frames'])), XSS_OUT=out,
               XSS_IMAGE=image + '.ppm')
    args = [os.path.join(NATIVE_BIN, t['hack']),
            '-geometry', f"{t['width']}x{t['height']}+0+0",
            # Xt's shell reads *minWidth/*minHeight (deco has them as its
            # own resources) and, with no base size, XWMGeometry adds the
            # min size to -geometry: deco's window came out 340x220.
            '-xrm', '*baseWidth: 0', '-xrm', '*baseHeight: 0',
            # The shell's 1-pixel border put the window's origin at (1, 1)
            # on the root, unlike the web (and xscreensaver's own windows);
            # fluidballs works in root coordinates, so its float physics
            # rounded differently and drifted apart after ~40 frames.
            # By class: the shell's is BorderWidth, while a hack's own
            # borderWidth resource (twang's) is read as class Integer.
            '-xrm', '*BorderWidth: 0']
    for k, v in t.get('settings', {}).items():
        if not k.startswith('-'):           # a resource name
            args += ['-xrm', f'*{k}: {v}']
        else:
            args += [k] if v is True else [k, str(v)]
    r = subprocess.run(args, env=env, capture_output=True, text=True,
                       timeout=60)
    if r.returncode != 0:
        raise RuntimeError(f"native {t['hack']} exited {r.returncode}: "
                           + r.stderr[-2000:])
    for f in t['frames']:
        ppm = f'{out}-{f:04d}.ppm'
        Image.open(ppm).save(ppm[:-4] + '.png')
        os.remove(ppm)


def run_wasm(tests, url, image):
    jobs = []
    for t in tests:
        settings = {k: ('True' if v is True else str(v))
                    for k, v in t.get('settings', {}).items()}
        jobs.append(dict(hack=t['hack'], seed=t['seed'], width=t['width'],
                         height=t['height'], frames=t['frames'],
                         settings=settings,
                         image=url + os.path.relpath(image + '.png', PORT_DIR),
                         out=os.path.join(OUT_DIR, 'wasm', t['hack']),
                         timeout=1000 * t.get('timeout', 180)))
    jobs_file = os.path.join(OUT_DIR, 'jobs.json')
    with open(jobs_file, 'w') as f:
        json.dump(jobs, f)
    r = subprocess.run(['node', os.path.join(PORT_DIR, 'test', 'run-wasm.js'),
                        url + 'test/harness.html', jobs_file],
                       capture_output=True, text=True, timeout=120 + sum(j["timeout"] for j in jobs) // 1000)
    results = {}
    for line in r.stdout.splitlines():
        try:
            j = json.loads(line)
            results[j['hack']] = j
        except ValueError:
            pass
    if not results:
        raise RuntimeError('run-wasm.js failed: ' + r.stderr[-2000:])
    return results


def compare(t):
    rows = []
    for f in t['frames']:
        n = os.path.join(OUT_DIR, 'native', f"{t['hack']}-{f:04d}.png")
        w = os.path.join(OUT_DIR, 'wasm', f"{t['hack']}-{f:04d}.png")
        if not (os.path.exists(n) and os.path.exists(w)):
            rows.append(dict(frame=f, ssim=0.0, missing=True))
            continue
        a, b = Image.open(n), Image.open(w)
        if a.size != b.size:
            rows.append(dict(frame=f, ssim=0.0, size=[a.size, b.size]))
            continue
        d = os.path.join(OUT_DIR, 'diff', f"{t['hack']}-{f:04d}.png")
        diff_image(a, b).save(d)
        rows.append(dict(frame=f, ssim=round(ssim(luma(a), luma(b)), 4)))
    return rows


def write_report(results):
    rows = []
    for name, r in results.items():
        status = 'pass' if r['pass'] else 'FAIL'
        rows.append(f"<h2 class={status}>{name}: {status} "
                    f"(min SSIM {r['min_ssim']})</h2>")
        if r.get('error'):
            rows.append(f"<pre>{r['error']}</pre>")
        for fr in r['frames']:
            img = lambda kind: f"<img src='{kind}/{name}-{fr['frame']:04d}.png'>"
            rows.append(f"<div>frame {fr['frame']}: SSIM {fr['ssim']}"
                        f"<br>{img('native')} {img('wasm')} {img('diff')}</div>")
    html = ("<!doctype html><meta charset=utf-8><title>xscreensaver port: "
            "native vs wasm</title><style>body{font:14px sans-serif;"
            "background:#111;color:#ddd} .pass{color:#6c6} .FAIL{color:#f66}"
            " img{margin:4px;border:1px solid #333}</style>"
            "<h1>Native (left) vs WebAssembly (middle), diff (right)</h1>"
            + '\n'.join(rows))
    with open(os.path.join(OUT_DIR, 'report.html'), 'w') as f:
        f.write(html)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('hacks', nargs='*')
    ap.add_argument('--all', action='store_true',
                    help='also survey every hack not in test/hacks.json')
    ap.add_argument('--no-build', action='store_true',
                    help='skip rebuilding the native hacks')
    ap.add_argument('--frames',
                    help='comma-separated frames to capture, overriding '
                         'test/hacks.json (for debugging)')
    args = ap.parse_args()

    tests = [t for t in load_config(args.all) if not args.hacks or t['hack'] in args.hacks]
    if args.frames:
        for t in tests:
            t['frames'] = [int(f) for f in args.frames.split(',')]
    if not tests:
        sys.exit('no such hack in test/hacks.json')

    if os.path.isdir(OUT_DIR):
        shutil.rmtree(OUT_DIR)
    for d in ('native', 'wasm', 'diff'):
        os.makedirs(os.path.join(OUT_DIR, d))

    if not args.no_build:
        subprocess.run([os.path.join(PORT_DIR, 'test', 'build-native.sh')]
                       + [t['hack'] for t in tests], check=True)

    results = {}
    images = {}
    for t in tests:
        size = (t['width'], t['height'])
        if size not in images:
            images[size] = make_test_image(*size)

    with Xvfb() as display:
        for t in tests:
            results[t['hack']] = {'frames': [], 'min_ssim': t['min_ssim']}
            try:
                run_native(t, display, images[(t['width'], t['height'])])
            except Exception as e:  # noqa: BLE001 - reported below
                results[t['hack']]['error'] = str(e)

    with Server() as url:
        by_size = {}
        for t in tests:
            by_size.setdefault((t['width'], t['height']), []).append(t)
        wasm = {}
        for size, group in by_size.items():
            wasm.update(run_wasm(group, url, images[size]))

    failed = 0
    for t in tests:
        r = results[t['hack']]
        w = wasm.get(t['hack'], {})
        if not w.get('ok'):
            r['error'] = (r.get('error', '') + '\nwasm: ' +
                          w.get('error', 'no result') + '\n' +
                          '\n'.join(w.get('log', [])[-20:])).strip()
        r['frames'] = compare(t)
        r['pass'] = (not r.get('error') and
                     all(f['ssim'] >= t['min_ssim'] for f in r['frames']))
        failed += not r['pass']
        scores = ' '.join(f"{f['frame']}:{f['ssim']}" for f in r['frames'])
        print(f"{'PASS' if r['pass'] else 'FAIL'} {t['hack']:14} "
              f"min {t['min_ssim']}  {scores}")
        if r.get('error'):
            print('    ' + r['error'].replace('\n', '\n    '))

    write_report(results)
    with open(os.path.join(OUT_DIR, 'results.json'), 'w') as f:
        json.dump(results, f, indent=1)
    print(f"\n{len(tests) - failed}/{len(tests)} passed; "
          f"report: {os.path.relpath(os.path.join(OUT_DIR, 'report.html'))}")
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
