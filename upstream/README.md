# Upstream xscreensaver source

`xscreensaver/` holds the **unmodified** xscreensaver release, extracted as-is
from the official tarball. Don't edit files here: keep WASM port changes in a
separate tree or as patches, so they stay diffable against upstream.

| Field   | Value |
|---------|-------|
| Version | 6.17 |
| Source  | https://www.jwz.org/xscreensaver/xscreensaver-6.17.tar.gz |
| SHA-256 | `258ccca06de822d500c249ac87aa16f0f6218ec200eadcdbe6678c7c52718271` (xscreensaver-6.17.tar.gz) |

To upgrade, replace `xscreensaver/` with the new tarball's contents
(`tar -xzf xscreensaver-X.YY.tar.gz -C upstream/xscreensaver --strip-components=1`
into an emptied directory) and update this table.
