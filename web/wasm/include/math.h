// Minimalny math.h dla WebAssembly bez biblioteki C.
// Funkcje z instrukcjami WebAssembly (sqrt, floor, ceil, fabs, min, rint) są wbudowane,
// a trygonometria/potęgi pochodzą z JavaScriptu (Math.*) – patrz libc.c.
#ifndef GITARAFX_WASM_MATH_H
#define GITARAFX_WASM_MATH_H

#define M_PI 3.14159265358979323846

double sin(double x);
double cos(double x);
double pow(double x, double y);
double exp(double x);
double atan2(double y, double x);
float sinf(float x);
float cosf(float x);
float powf(float x, float y);
float expf(float x);
float atan2f(float y, float x);
double exp2(double x); // kompilator zamienia pow(2, x) na exp2
float exp2f(float x);

static inline double sqrt(double x) { return __builtin_sqrt(x); }
static inline float sqrtf(float x) { return __builtin_sqrtf(x); }
static inline double floor(double x) { return __builtin_floor(x); }
static inline float floorf(float x) { return __builtin_floorf(x); }
static inline double ceil(double x) { return __builtin_ceil(x); }
static inline double fabs(double x) { return __builtin_fabs(x); }
static inline float fabsf(float x) { return __builtin_fabsf(x); }
static inline double fmin(double a, double b) { return a < b ? a : b; }
static inline double fmax(double a, double b) { return a > b ? a : b; }
static inline long lrint(double x) { return (long)__builtin_rint(x); }
static inline long lrintf(float x) { return (long)__builtin_rintf(x); }

#endif
