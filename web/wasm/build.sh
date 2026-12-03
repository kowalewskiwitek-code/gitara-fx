#!/usr/bin/env bash
# Buduje web/fx.wasm z tych samych silników C co wtyczka na iOS i aplikacja na Androida.
# Wymaga clang z targetem wasm32 i wasm-ld (pakiety: clang, lld). Bez Emscripten.
set -euo pipefail
cd "$(dirname "$0")"
ROOT=../..
OUT=${1:-../fx.wasm}
CC=${CC:-clang}

FLAGS=(--target=wasm32 -O3 -std=c11 -nostdlibinc -Iinclude -I"$ROOT/chorus-auv3/DSP" -I"$ROOT/effects-android/dsp"
       -fno-math-errno -Wall -Wextra -Werror)
# Bez -ffast-math: wynik ma się zgadzać z wersją natywną (porównywaną w testach).

OBJ=$(mktemp -d)
trap 'rm -rf "$OBJ"' EXIT
$CC "${FLAGS[@]}" -fno-builtin -c libc.c -o "$OBJ/libc.o"
$CC "${FLAGS[@]}" -c web_chain.c -o "$OBJ/web_chain.o"
$CC "${FLAGS[@]}" -c "$ROOT/chorus-auv3/DSP/ChorusDSP.c" -o "$OBJ/chorus.o"
$CC "${FLAGS[@]}" -c "$ROOT/effects-android/dsp/LofiDSP.c" -o "$OBJ/lofi.o"
wasm-ld --no-entry --strip-all --initial-memory=1048576 --max-memory=33554432 \
  --stack-first -z stack-size=65536 \
  "$OBJ/libc.o" "$OBJ/web_chain.o" "$OBJ/chorus.o" "$OBJ/lofi.o" -o "$OUT"
echo "Zbudowano $OUT ($(wc -c < "$OUT") bajtów)"
