// Efekt lo-fi „zepsutego cyfrowego dźwięku” – własny projekt w duchu pedałów typu Lossy:
//  - LOSS: degradacja widma jak w mocno skompresowanym pliku (kwantyzacja pasm, obcięte pasmo,
//    pasma znikające z ramki na ramkę),
//  - MODE Inverse: słychać tylko to, co „kodek” wyrzucił,
//  - PACKET: losowe zaniki (Drop) albo zacięcia (Repeat) jak przy zrywającym się połączeniu,
//  - FILTER (dolno-/górnoprzepustowy), VERB, FREEZE (zamrożone widmo), MIX, GAIN, limiter.
// Przetwarzanie w ramkach STFT 512 próbek z przeskokiem 256 → stałe opóźnienie 512 próbek
// (ok. 10,7 ms przy 48 kHz); sygnał czysty jest opóźniany tak samo, żeby MIX nie dawał filtra grzebieniowego.
//
// Czyste C bez zależności, czasu rzeczywistego (bez alokacji w lofi_process).
#ifndef LOFI_DSP_H
#define LOFI_DSP_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LofiDSP LofiDSP;

// Parametry 0…1; przełączniki 0 albo 1.
enum {
    LOFI_PARAM_LOSS        = 0, // stopień degradacji
    LOFI_PARAM_MODE        = 1, // 0 = Standard, 1 = Inverse
    LOFI_PARAM_PACKET      = 2, // ilość utraconych „pakietów”
    LOFI_PARAM_PACKET_MODE = 3, // 0 = Drop (dziury), 1 = Repeat (zacięcia)
    LOFI_PARAM_FILTER      = 4, // 0.5 = wyłączony; w lewo dolnoprzepustowy, w prawo górnoprzepustowy
    LOFI_PARAM_VERB        = 5, // ilość pogłosu
    LOFI_PARAM_FREEZE      = 6, // 0/1 – zamrożenie widma
    LOFI_PARAM_MIX         = 7, // sygnał czysty ↔ efekt
    LOFI_PARAM_GAIN        = 8, // głośność wyjścia (-24 … +6 dB, 0.8 = 0 dB)
    LOFI_PARAM_COUNT       = 9
};

enum { LOFI_MAX_CHANNELS = 2, LOFI_LATENCY_SAMPLES = 512 };

LofiDSP *lofi_create(unsigned int seed);
void lofi_destroy(LofiDSP *dsp);

// Przydziela pamięć – poza wątkiem audio. Zwraca 0 przy powodzeniu.
int lofi_prepare(LofiDSP *dsp, double sampleRate, int channels);
void lofi_reset(LofiDSP *dsp);

// Bezpieczne z dowolnego wątku (atomowe).
void lofi_set_param(LofiDSP *dsp, int index, float value);
float lofi_get_param(const LofiDSP *dsp, int index);
float lofi_default_param(int index);

// `in` i `out` mogą wskazywać te same bufory.
void lofi_process(LofiDSP *dsp, const float *const *in, float *const *out, int channels, int frames);

#ifdef __cplusplus
}
#endif

#endif
