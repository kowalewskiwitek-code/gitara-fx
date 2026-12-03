#!/usr/bin/env bash
# Wszystkie testy wersji webowej: budowa fx.wasm, zgodność WebAssembly z natywnym C, test strony w Chromium.
# Użycie: web/tests/run.sh [zrzut.png]   (wymaga: clang, wasm-ld, node, Playwright z Chromium)
set -euo pipefail
cd "$(dirname "$0")"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

../wasm/build.sh
cc -O2 -std=c11 -Wall -Wextra -Werror -I../../chorus-auv3/DSP -I../../effects-android/dsp native_ref.c ../wasm/web_chain.c \
  ../../chorus-auv3/DSP/ChorusDSP.c ../../effects-android/dsp/LofiDSP.c -lm -o "$TMP/native_ref"
"$TMP/native_ref" "$TMP/in.f32" "$TMP/ref.f32"
node wasm_test.mjs ../fx.wasm "$TMP/in.f32" "$TMP/ref.f32"
node e2e.mjs "${1:-}"
