// Silnik chorusa/vibrato w stylu pierwszego chorusa Bossa – CE-1 Chorus Ensemble (1976):
//  - preamp z przełącznikiem Normal/High (lekkie, asymetryczne nasycenie),
//  - krótka linia opóźniająca jak 512-stopniowy układ BBD (ok. 1,3–4,3 ms),
//  - CHORUS: jedno pokrętło Intensity (trójkątne LFO ok. 0,42–3,1 Hz),
//  - VIBRATO: osobne Rate (sinus ok. 3,1–11 Hz) i Depth, sam sygnał z efektem,
//  - wyjście mono (czysty + efekt 50/50) albo stereo (lewy = czysty, prawy = efekt).
// To niezależne przybliżenie brzmienia na podstawie publicznych opisów, nie kopia układu.
//
// Czyste C bez zależności: ten sam kod działa we wtyczce AUv3 (iOS) i w teście na Linuksie.
#ifndef CHORUS_DSP_H
#define CHORUS_DSP_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ChorusDSP ChorusDSP;

// Parametry; wszystkie w zakresie 0…1. Przełączniki: 0 albo 1.
enum {
    CHORUS_PARAM_LEVEL     = 0, // głośność wyjścia (-24 … +6 dB, 0.8 = 0 dB)
    CHORUS_PARAM_INPUT     = 1, // preamp: 0 = Normal, 1 = High
    CHORUS_PARAM_MODE      = 2, // 0 = Chorus, 1 = Vibrato
    CHORUS_PARAM_INTENSITY = 3, // chorus
    CHORUS_PARAM_VIB_RATE  = 4, // vibrato
    CHORUS_PARAM_VIB_DEPTH = 5, // vibrato
    CHORUS_PARAM_OUTPUT    = 6, // 0 = Mono (mix), 1 = Stereo (czysty L / efekt P)
    CHORUS_PARAM_COUNT     = 7
};

enum { CHORUS_MAX_CHANNELS = 2 };

ChorusDSP *chorus_create(void);
void chorus_destroy(ChorusDSP *dsp);

// Przydziela pamięć – wywoływać poza wątkiem audio. Zwraca 0 przy powodzeniu.
int chorus_prepare(ChorusDSP *dsp, double sampleRate, int channels);
// Czyści stan (linię opóźniającą, filtry, LFO). Bez alokacji.
void chorus_reset(ChorusDSP *dsp);

// Bezpieczne z dowolnego wątku (atomowe).
void chorus_set_param(ChorusDSP *dsp, int index, float value);
float chorus_get_param(const ChorusDSP *dsp, int index);

// Przetwarza `frames` próbek. `in` i `out` mogą wskazywać te same bufory (przetwarzanie w miejscu).
// Przy 2 kanałach wejście jest sumowane do mono (jak w oryginale), a wyjście zależy od OUTPUT.
// Czasu rzeczywistego: bez alokacji i blokad.
void chorus_process(ChorusDSP *dsp, const float *const *in, float *const *out, int channels, int frames);

// Wartości domyślne parametrów.
float chorus_default_param(int index);

#ifdef __cplusplus
}
#endif

#endif
