# Pinned build environment for the web port.  Everyone (CI, cloud test
# instance, local dev) builds with exactly this Emscripten.
#
#   docker build -t wasmss-build port
#   docker run --rm -v "$PWD":/src -w /src/port wasmss-build make -j"$(nproc)"
#
FROM emscripten/emsdk:7.0.3
RUN apt-get update \
 && apt-get install -y --no-install-recommends make python3 \
 && rm -rf /var/lib/apt/lists/*
