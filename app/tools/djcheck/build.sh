#!/bin/sh
# djcheck.wasm, the paste page's song check (then: python3 tools/djcheck/embed.py). W is the folder holding app/,
# fm1-base/ and emsdk/ (default /w, as in: docker run --rm -v "$PWD":/w fm1build:1 sh /w/app/tools/djcheck/build.sh)
W=${W:-/w}
export PATH=$W/emsdk/upstream/emscripten:$W/emsdk/node/24.19.0_64bit/bin:$PATH EM_CONFIG=$W/emsdk/.emscripten
cd $W/app/tools/djcheck
emcc -O2 -DPLAT_HOST -I$W/fm1-base/include djcheck.c ../../dollj.c -o djcheck.wasm --no-entry \
  -s STANDALONE_WASM=1 -s INITIAL_MEMORY=1048576 -s ALLOW_MEMORY_GROWTH=0 -s TOTAL_STACK=262144 \
  -s EXPORTED_FUNCTIONS='["_chk_src","_chk_err","_chk_pos","_chk_t","_chk_why","_chk_run","_chk_room","_chk_mem"]' 2>&1 | grep -v warning | head
ls -la djcheck.wasm
