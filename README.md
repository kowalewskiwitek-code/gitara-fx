# Gitara FX

Efekty gitarowe pisane od zera, ze wspólnymi silnikami dźwięku w czystym C:

| Folder | Co to jest | Gdzie działa |
|---|---|---|
| `chorus-auv3/` | **Vintage Ensemble** – chorus i vibrato w stylu Boss CE-1, wtyczka Audio Unit (AUv3) | GarageBand na iPhone/iPad |
| `effects-android/` | **Gitara FX** – aplikacja do grania na żywo: Vintage Ensemble + **Lo-Fi Codec** (zepsuty cyfrowy dźwięk), nagrywanie WAV | Android 10+ (najlepiej z interfejsem USB) |
| `web/` | **Gitara FX w przeglądarce** – te same efekty (WebAssembly), granie na żywo i nagrywanie WAV | Safari na iPhonie, Chrome na Androidzie, komputer |

Silniki dźwięku: `chorus-auv3/DSP/ChorusDSP.c` (chorus/vibrato) i `effects-android/dsp/LofiDSP.c` (lo-fi).
Oba mają testy, które działają na zwykłym komputerze (szczegóły w README każdego folderu).

## Wersja w przeglądarce (bez instalacji)

https://kowalewskiwitek-code.github.io/gitara-fx/

Otwórz w Safari na iPhonie (iOS 15+), podłącz interfejs USB i słuchawki, naciśnij Start.
Udostępnij → „Do ekranu początkowego” – strona działa wtedy jak aplikacja. Nie wymaga podpisywania co 7 dni.
Opóźnienie jest zwykle większe niż w aplikacji natywnej (strona pokazuje je na ekranie).
Po przejściu do innej aplikacji i powrocie dźwięk wraca sam (jak w stroiku): strona wznawia go albo
otwiera wejście na nowo, gdy iOS je odciął; jeśli iOS wymaga dotknięcia, wystarczy stuknąć ekran.
Działa jako samodzielna strona, nie jako wtyczka w GarageBand – nagranie WAV można zaimportować do GarageBand.

Strona publikuje się sama (`.github/workflows/web.yml`) po każdej zmianie – wymaga publicznego repozytorium
i jednorazowego ustawienia Settings → Pages → Source: „GitHub Actions”.
Testy lokalnie: `web/tests/run.sh` (clang z wasm-ld, Node, Playwright).

## Pobieranie

GitHub Actions buduje pliki przy każdej zmianie i wystawia je w wydaniach (Releases):

- iPhone/iPad: `BBDChorus.ipa` (wydanie `chorus-ios`) – instalacja przez Sideloadly, patrz `chorus-auv3/README.md`
- Android: `GitaraFX.apk` (wydanie `gitara-fx-android`) – patrz `effects-android/README.md`

Repozytorium jest prywatne, więc do pobrania plików z wydań trzeba być zalogowanym na GitHubie
(na telefonie: w przeglądarce albo w aplikacji GitHub).

Efekty to niezależne implementacje brzmienia w duchu klasycznych pedałów – nie kopiują kodu,
układów ani wyglądu oryginałów.
