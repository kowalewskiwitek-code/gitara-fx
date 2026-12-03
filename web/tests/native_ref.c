// Wersja natywna toru z web_chain.c – zapisuje wejście i wyjście scenariusza testowego
// (surowe float32), które test w Node porównuje z wynikiem WebAssembly.
// Budowanie i uruchomienie: web/tests/run.sh
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scenario.h"

int fx_init(void);
int fx_prepare(double sampleRate);
void fx_set(int effect, int index, float value);
float *fx_input(void);
float *fx_output_l(void);
float *fx_output_r(void);
void fx_process(int frames);

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "użycie: native_ref wejście.f32 wyjście.f32\n"); return 2; }
    const int total = SCENARIO_SECONDS * SCENARIO_RATE;
    float *in = malloc(sizeof(float) * total), *out = malloc(sizeof(float) * total * 2);
    scenario_input(in, total);

    fx_init();
    fx_prepare(SCENARIO_RATE);
    for (int pos = 0, block = 0; pos < total; pos += SCENARIO_BLOCK, block++) {
        scenario_params(block, fx_set);
        memcpy(fx_input(), in + pos, sizeof(float) * SCENARIO_BLOCK);
        fx_process(SCENARIO_BLOCK);
        for (int i = 0; i < SCENARIO_BLOCK; i++) {
            out[2 * (pos + i)] = fx_output_l()[i];
            out[2 * (pos + i) + 1] = fx_output_r()[i];
        }
    }
    FILE *f = fopen(argv[1], "wb"); fwrite(in, sizeof(float), total, f); fclose(f);
    f = fopen(argv[2], "wb"); fwrite(out, sizeof(float), (size_t)total * 2, f); fclose(f);
    return 0;
}
