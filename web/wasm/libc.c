// Najmniejszy możliwy „libc” dla silników efektów w WebAssembly.
// - pamięć: prosty alokator z listą wolnych bloków (alokacje są rzadkie: tylko przy starcie/zmianie Hz),
// - mem*: pętle bajtowe (budowane z -fno-builtin, żeby kompilator nie zamienił ich na wywołania samych siebie),
// - matematyka: import z JavaScriptu (Math.sin itd.).
#include <stddef.h>
#include <stdint.h>

#include "math.h"
#include "stdlib.h"
#include "string.h"

#define IMPORT(name) __attribute__((import_module("env"), import_name(name)))

IMPORT("sin") double js_sin(double);
IMPORT("cos") double js_cos(double);
IMPORT("pow") double js_pow(double, double);
IMPORT("exp") double js_exp(double);
IMPORT("atan2") double js_atan2(double, double);

double sin(double x) { return js_sin(x); }
double cos(double x) { return js_cos(x); }
double pow(double x, double y) { return js_pow(x, y); }
double exp(double x) { return js_exp(x); }
double atan2(double y, double x) { return js_atan2(y, x); }
float sinf(float x) { return (float)js_sin(x); }
float cosf(float x) { return (float)js_cos(x); }
float powf(float x, float y) { return (float)js_pow(x, y); }
float expf(float x) { return (float)js_exp(x); }
float atan2f(float y, float x) { return (float)js_atan2(y, x); }
double exp2(double x) { return js_pow(2.0, x); }
float exp2f(float x) { return (float)js_pow(2.0, x); }

void *memset(void *dst, int value, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    while (n--) *d++ = (unsigned char)value;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else if (d > s) {
        d += n; s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

// ---- Alokator ---------------------------------------------------------------------------
// Bloki z nagłówkiem (rozmiar); zwolnione trafiają na listę i są używane ponownie (first-fit).

extern unsigned char __heap_base;

typedef struct Block { size_t size; struct Block *next; } Block;

static uintptr_t heapTop = 0;
static Block *freeList = NULL;

#define ALIGN 16
#define HEADER ((sizeof(Block) + ALIGN - 1) & ~(size_t)(ALIGN - 1))

static int ensure_memory(uintptr_t end) {
    uintptr_t have = (uintptr_t)__builtin_wasm_memory_size(0) * 65536u;
    if (end <= have) return 1;
    uintptr_t pages = (end - have + 65535u) / 65536u;
    return __builtin_wasm_memory_grow(0, pages) != (size_t)-1;
}

void *malloc(size_t size) {
    if (size == 0) size = 1;
    size = (size + ALIGN - 1) & ~(size_t)(ALIGN - 1);
    Block **prev = &freeList;
    for (Block *b = freeList; b; prev = &b->next, b = b->next) {
        if (b->size >= size) {
            *prev = b->next;
            return (unsigned char *)b + HEADER;
        }
    }
    if (heapTop == 0) heapTop = ((uintptr_t)&__heap_base + ALIGN - 1) & ~(uintptr_t)(ALIGN - 1);
    uintptr_t start = heapTop, end = start + HEADER + size;
    if (!ensure_memory(end)) return NULL;
    heapTop = end;
    Block *b = (Block *)start;
    b->size = size;
    b->next = NULL;
    return (unsigned char *)b + HEADER;
}

void *calloc(size_t count, size_t size) {
    size_t total = count * size;
    if (size && total / size != count) return NULL;
    void *p = malloc(total);
    if (p) memset(p, 0, total);
    return p;
}

void free(void *ptr) {
    if (!ptr) return;
    Block *b = (Block *)((unsigned char *)ptr - HEADER);
    b->next = freeList;
    freeList = b;
}
