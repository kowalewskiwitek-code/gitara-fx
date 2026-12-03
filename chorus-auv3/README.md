# Vintage Ensemble – chorus i vibrato w stylu Boss CE-1 dla GarageBand (iPhone/iPad)

Wtyczka **Audio Unit (AUv3)** wzorowana na pierwszym chorusie Bossa – **CE-1 Chorus Ensemble** (1976).
GarageBand widzi ją jak każdą inną wtyczkę: **Audio Units → DIY FX → Vintage Ensemble**.

Co odwzorowuje (na podstawie publicznych opisów oryginału):

- **preamp** z przełącznikiem **Normal/High** – lekkie, asymetryczne nasycenie, które daje CE-1 jego „ciepło”,
- krótką linię opóźniającą jak **512-stopniowy układ BBD** (MN3002): ok. 1,3–4,3 ms, z filtrami jak przy BBD,
- **CHORUS** sterowany jednym pokrętłem **Intensity** (trójkątne LFO ok. 0,42–3,1 Hz),
- **VIBRATO** z osobnymi **Rate** (sinus ok. 3,1–11 Hz) i **Depth** – sam sygnał z efektem,
- wyjście **Mono** (czysty + efekt 50/50) albo **Stereo** (lewy kanał czysty, prawy z efektem – jak dwa wyjścia oryginału).

To niezależna implementacja brzmienia – nie kopiuje kodu, układu ani wyglądu oryginału.
Wartości strojenia są przybliżeniem; oryginalne egzemplarze też się między sobą różnią.

## Pokrętła

| Element | Co robi |
|---|---|
| **LEVEL** | głośność wyjścia; 80% = bez zmiany głośności (-24 … +6 dB) |
| **INPUT** | Normal albo High – mocniejszy preamp (więcej „ciepła”, głośniej) |
| **CHORUS / VIBRATO** | tryb pracy (w oryginale footswitch); przełączanie bez trzasków |
| **INTENSITY** | chorus: prędkość falowania |
| **VIB RATE / VIB DEPTH** | vibrato: prędkość i głębokość |
| **OUTPUT** | Mono albo Stereo (działa na ścieżce stereo) |

Na start: chorus, INTENSITY ok. 40%, LEVEL 80%, wyjście Mono.
W menu „Presety” na wtyczce jest 7 gotowych ustawień. Dwuklik na pokrętle przywraca wartość domyślną.

## Instalacja na iPadzie/iPhonie (bez Maca)

Apple pozwala instalować aplikacje spoza App Store tylko po podpisaniu ich własnym Apple ID.
Najprościej przez **Sideloadly** (Windows albo Mac):

1. Pobierz `BBDChorus.ipa`:
   https://github.com/kowalewskiwitek-code/gitara-fx/releases/download/chorus-ios/BBDChorus.ipa
2. Zainstaluj Sideloadly (sideloadly.io) oraz iTunes i iCloud w wersji ze strony Apple (nie ze sklepu Microsoft).
3. Podłącz iPada kablem, otwórz Sideloadly, przeciągnij `BBDChorus.ipa`, wpisz swoje Apple ID i kliknij Start.
4. Na iPadzie: **Ustawienia → Ogólne → VPN i urządzenia** → zaufaj swojemu Apple ID.
   W iOS 16 i nowszych włącz też **Ustawienia → Prywatność i ochrona → Tryb dewelopera** (wymaga restartu).
5. Uruchom raz aplikację **Vintage Ensemble**, żeby system zarejestrował wtyczkę.

Z darmowym Apple ID podpis wygasa po **7 dniach**: trzeba wtedy powtórzyć krok 3 (ustawienia
w projektach GarageBand zostają). Z płatnym kontem dewelopera Apple podpis działa rok.

## Użycie w GarageBand

1. Otwórz projekt i ścieżkę gitary (Amp albo Audio Recorder).
2. Ustawienia ścieżki → **Wtyczki i EQ** → **Edytuj** → **+** w pustym slocie.
3. **Audio Units** → **DIY FX** → **Vintage Ensemble**.
4. Stuknij nazwę wtyczki, żeby otworzyć pokrętła.

Chorus brzmi najlepiej **po** przesterze/wzmacniaczu, więc postaw go w slocie za nim.
Wyjście Stereo ma sens tylko na ścieżce stereo – na mono wtyczka zawsze miksuje oba sygnały.

## Budowanie samemu (Mac z Xcode)

```sh
brew install xcodegen
cd chorus-auv3
xcodegen generate
open BBDChorus.xcodeproj
```

W Xcode wybierz swój zespół (Signing & Capabilities) dla obu celów, podłącz iPada i uruchom.

Plik IPA buduje też automatycznie GitHub Actions (`.github/workflows/chorus-ios.yml`)
przy każdej zmianie w tym folderze.

## Struktura

- `DSP/ChorusDSP.c` – silnik dźwięku w czystym C (czas rzeczywisty, bez alokacji przy przetwarzaniu)
- `Extension/` – Audio Unit (`BBDChorusAudioUnit.swift`) i interfejs z pokrętłami
- `App/` – aplikacja-kontener z instrukcją
- `Tests/dsp_test.c` – test silnika; z argumentem katalogu zapisuje próbki WAV do odsłuchu:

```sh
cd chorus-auv3/Tests
cc -O2 -std=c11 -I../DSP dsp_test.c ../DSP/ChorusDSP.c -lm -o dsp_test && ./dsp_test .
```
