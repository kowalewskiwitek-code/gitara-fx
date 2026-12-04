# Gitara FX – efekty gitarowe na Androida

Aplikacja do grania na żywo przez telefon z Androidem (najlepiej z interfejsem USB, np. iRig)
z dwoma efektami połączonymi szeregowo:

**gitara → wzmocnienie wejścia → Vintage Ensemble → Lo-Fi Codec → słuchawki**

Każdy efekt włącza się osobno (bez trzasków). Ustawienia są zapamiętywane.
Można nagrać to, co słychać, do pliku WAV i od razu go udostępnić (np. do BandLab).

Pobierz: https://github.com/kowalewskiwitek-code/gitara-fx/releases/download/gitara-fx-android/GitaraFX.apk

## Efekty

### Vintage Ensemble – chorus i vibrato w stylu Boss CE-1
Ten sam silnik co we wtyczce na iPhone'a (`chorus-auv3/DSP`): preamp Normal/High, krótka linia BBD,
Chorus (Intensity) albo Vibrato (Rate, Depth), wyjście Mono albo Stereo (lewy czysty, prawy z efektem).

### Lo-Fi Codec – „zepsuty cyfrowy dźwięk”
Własny efekt w duchu pedałów typu Lossy (nie kopia ich algorytmu):

| Element | Co robi |
|---|---|
| **Loss** | degradacja jak w mocno skompresowanym pliku: zgrubna kwantyzacja pasm, obcięta góra, pasma znikające z ramki na ramkę („podwodne”, „cyfrowe chmurki”) |
| **Tryb** | Standard albo **Inverse** – słychać tylko to, co „kodek” wyrzucił |
| **Packet** + **Drop/Repeat** | losowe zaniki albo zacięcia jak przy zrywającym się połączeniu |
| **Filter** | środek = wyłączony; w lewo dolnoprzepustowy, w prawo górnoprzepustowy |
| **Verb** | pogłos |
| **Mix**, **Gain** | proporcja efektu i głośność (z limiterem na wyjściu) |
| **FREEZE** | zatrzymuje aktualne brzmienie jako ciągły dźwięk – grasz na jego tle |

Lo-Fi Codec przetwarza dźwięk w ramkach, więc dodaje ok. 10,7 ms opóźnienia (przy 48 kHz),
tylko gdy jest włączony.

## Instalacja

1. Na telefonie otwórz link do `GitaraFX.apk` powyżej i pobierz plik.
2. Otwórz pobrany plik; Android zapyta o zgodę na instalację z tego źródła (przeglądarki) – zezwól.
3. Uruchom **Gitara FX** i zezwól na dostęp do wejścia audio.

Wymagany Android 10 lub nowszy. Aktualizacje instalują się na poprzednią wersję (ustawienia zostają).

## Granie

1. Podłącz interfejs USB (gitara do wejścia, słuchawki do interfejsu albo telefonu).
2. „Urządzenia”: zostaw **Automatycznie** – aplikacja sama wybierze interfejs USB.
   Jeśli gitara jest w drugim wejściu interfejsu, wybierz **Kanał 2**.
3. Naciśnij **Start**, ustaw **Wzmocnienie wejścia** tak, żeby wskaźnik „Wejście” nie dochodził do końca.
4. Nie używaj głośnika telefonu jako wyjścia – mikrofon złapie dźwięk i powstanie sprzężenie.

Opóźnienie zależy od telefonu: aplikacja pokazuje je na ekranie. Poniżej ok. 20 ms gra się wygodnie.
Gdy aplikacja zejdzie do tła, dźwięk się zatrzymuje (Android nie pozwala na wejście audio w tle bez
dodatkowej usługi), a po powrocie do aplikacji startuje sam z tymi samymi urządzeniami. Trwające nagranie
zostaje przy wyjściu zapisane.

## Budowanie i testy

APK buduje GitHub Actions (`.github/workflows/effects-android.yml`) przy każdej zmianie w tym folderze.
Lokalnie (Android Studio albo `gradle -p effects-android assembleRelease`) potrzebne są Android SDK i NDK.

Testy silników dźwięku i toru efektów bez Androida (z argumentem `wav` zapisuje próbki do odsłuchu):

```sh
cd effects-android/dsp/tests
cc -O2 -std=c11 -I.. lofi_test.c ../LofiDSP.c -lm -o lofi_test && mkdir -p wav && ./lofi_test wav
cc -O2 -std=c11 -c -I.. ../LofiDSP.c -o lofi.o
cc -O2 -std=c11 -c ../../../chorus-auv3/DSP/ChorusDSP.c -o chorus.o
c++ -O2 -std=c++17 -I../../app/src/main/cpp -I.. -I../../../chorus-auv3/DSP chain_test.cpp \
  ../../app/src/main/cpp/FxChain.cpp ../../app/src/main/cpp/Recorder.cpp lofi.o chorus.o -lpthread -o chain_test && ./chain_test /tmp
```

## Struktura

- `dsp/LofiDSP.c` – silnik Lo-Fi Codec (C, czas rzeczywisty)
- `app/src/main/cpp/FxChain.cpp` – tor efektów, wskaźniki; `Recorder.cpp` – nagrywanie WAV w osobnym wątku
- `app/src/main/cpp/AudioEngine.cpp` – strumienie Oboe (jednoczesne wejście/wyjście, niskie opóźnienie)
- `app/src/main/java/.../MainActivity.kt` – ekran (Jetpack Compose), urządzenia, zapis nagrań
