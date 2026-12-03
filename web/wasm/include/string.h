// Minimalny string.h dla WebAssembly bez biblioteki C (implementacje w libc.c).
#ifndef GITARAFX_WASM_STRING_H
#define GITARAFX_WASM_STRING_H

#include <stddef.h>

void *memset(void *dst, int value, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);

#endif
