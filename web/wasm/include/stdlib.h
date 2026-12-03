// Minimalny stdlib.h dla WebAssembly bez biblioteki C (alokator w libc.c).
#ifndef GITARAFX_WASM_STDLIB_H
#define GITARAFX_WASM_STDLIB_H

#include <stddef.h>

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void free(void *ptr);

#endif
